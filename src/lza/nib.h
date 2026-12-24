/* Adaptive 4-bit symbols with rANS. Private to the library.
   A model holds the cumulative counts of its symbols out of 32768; c[0] is always 0. Each symbol is coded with the mean of two models;
   both then move towards it, each at its own rate.
   Every symbol keeps a count of at least NIB_FLOOR - 1 in the mean: see research/rc2/NOTES.md. */
#ifndef AER_NIB_H
#define AER_NIB_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if defined(__ARM_NEON) && !defined(AER_SCALAR)
#include <arm_neon.h>
#define NIB_NEON 1
#endif

/* A file that codes defines the two rates first. */
#ifndef NIB_RATE_A
#define NIB_RATE_A 5
#define NIB_RATE_B 7
#endif
enum { NIB_FLOOR = 12, NIB_BITS = 15, NIB_LOW = 1 << 16 };
typedef struct { uint16_t c[16]; } nib;

/* Four rANS states share one stream. Which state codes a symbol is part of the format. */
enum { NIB_LANES = 4 };
typedef struct { uint16_t start, freq; } nib_rec;       /* both below 2^15; their top bits hold the lane */
typedef struct {
    nib_rec *rec;               /* encoder: what to code, in order */
    size_t n;
    uint32_t x[NIB_LANES];      /* decoder */
    const uint8_t *p, *end;     /* p may pass end; nothing is read there */
} nib_coder;

static inline void nib_init(void *v, size_t bytes) {
    nib *m = v;
    for (size_t i = 0; i < 16; i++) m->c[i] = (uint16_t)(i * 2048);
    for (size_t have = sizeof *m; have < bytes; have *= 2) memcpy((uint8_t *)v + have, v, have < bytes - have ? have : bytes - have);
}

/* Targets of the update for each symbol. */
extern const uint16_t nib_target[16][16];

/* What nib_code does. NIB_FAST needs 2 readable bytes in the stream for every symbol until the next check. */
enum { NIB_SAFE = 0, NIB_ENC = 1, NIB_FAST = 2 };

/* Codes one symbol: records s, or decodes it. a and b then move towards it. */
static inline __attribute__((always_inline)) unsigned nib_code(nib_coder *k, const int mode, const unsigned lane, nib *a, nib *b, unsigned s) {
    uint32_t x = mode == NIB_ENC ? 0 : k->x[lane], v = x & 32767;
    uint16_t mean[17];
    mean[16] = 32768;
#ifdef NIB_NEON
    uint16x8_t a0 = vld1q_u16(a->c), a1 = vld1q_u16(a->c + 8), b0 = vld1q_u16(b->c), b1 = vld1q_u16(b->c + 8);
    uint16x8_t m0 = vhaddq_u16(a0, b0), m1 = vhaddq_u16(a1, b1);
    vst1q_u16(mean, m0);
    vst1q_u16(mean + 8, m1);
    if (mode != NIB_ENC) {
        uint16x8_t w = vdupq_n_u16((uint16_t)v);
        uint8x16_t le = vuzp1q_u8(vreinterpretq_u8_u16(vcleq_u16(m0, w)), vreinterpretq_u8_u16(vcleq_u16(m1, w)));
        uint64_t q = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(le), 4)), 0);
        s = (unsigned)(63 - __builtin_clzll(q)) >> 2;
    }
#else
    for (int i = 0; i < 16; i++) mean[i] = (uint16_t)((a->c[i] + b->c[i]) >> 1);
    if (mode != NIB_ENC)
        for (s = 15; mean[s] > v; s--) {}
#endif
    uint32_t lo = mean[s], f = mean[s + 1] - lo;
    if (mode == NIB_ENC) k->rec[k->n++] = (nib_rec){(uint16_t)(lo | (lane & 1) << 15), (uint16_t)(f | (lane >> 1) << 15)};
    else {
        uint32_t in = 0;
        x = f * (x >> NIB_BITS) + v - lo;
        if (mode == NIB_FAST || k->end - k->p >= 2) in = k->p[0] | (uint32_t)k->p[1] << 8;
        int need = x < NIB_LOW;
        k->x[lane] = need ? x << 16 | in : x;
        k->p += need * 2;
    }
#ifdef NIB_NEON
    int16x8_t t0 = vreinterpretq_s16_u16(vld1q_u16(nib_target[s])), t1 = vreinterpretq_s16_u16(vld1q_u16(nib_target[s] + 8));
#define NIB_MOVE(c, t, r) vreinterpretq_u16_s16(vsraq_n_s16(vreinterpretq_s16_u16(c), vsubq_s16(t, vreinterpretq_s16_u16(c)), r))
    vst1q_u16(a->c, NIB_MOVE(a0, t0, NIB_RATE_A));
    vst1q_u16(a->c + 8, NIB_MOVE(a1, t1, NIB_RATE_A));
    vst1q_u16(b->c, NIB_MOVE(b0, t0, NIB_RATE_B));
    vst1q_u16(b->c + 8, NIB_MOVE(b1, t1, NIB_RATE_B));
#undef NIB_MOVE
#else
    for (int i = 0; i < 16; i++) {      /* >> of a negative value rounds down on every supported compiler */
        a->c[i] = (uint16_t)(a->c[i] + ((nib_target[s][i] - a->c[i]) >> NIB_RATE_A));
        b->c[i] = (uint16_t)(b->c[i] + ((nib_target[s][i] - b->c[i]) >> NIB_RATE_B));
    }
#endif
    return s;
}
/* One symbol in each of the first n lanes. All lanes read their models before any lane writes one, and they write in order, so when two
   lanes use the same model the update of the later lane replaces that of the earlier one. This keeps loads from waiting for stores. */
static inline __attribute__((always_inline)) void nib_row(nib_coder *k, const int mode, const unsigned n, nib *const *a, nib *const *b, unsigned *s) {
    nib va[NIB_LANES], vb[NIB_LANES];
    _Pragma("clang loop unroll(full)") for (unsigned j = 0; j < NIB_LANES; j++) if (j < n) va[j] = *a[j], vb[j] = *b[j];
    _Pragma("clang loop unroll(full)") for (unsigned j = 0; j < NIB_LANES; j++) if (j < n) s[j] = nib_code(k, mode, j, &va[j], &vb[j], s[j]);
    _Pragma("clang loop unroll(full)") for (unsigned j = 0; j < NIB_LANES; j++) if (j < n) *a[j] = va[j], *b[j] = vb[j];
}
/* For lists coded by all lanes in lock-step. */
/* A list of n items is cut in NIB_LANES equal parts, the last one shorter. All lanes take one step in turn. */
static inline uint32_t lane_size(uint32_t n) { return (n + NIB_LANES - 1) / NIB_LANES; }
#define LANES(j) _Pragma("clang loop unroll(full)") for (unsigned j = 0; j < NIB_LANES; j++) if (j < n)
/* The list has w rows; lane j holds items j * w and up. Lanes that have an item in row i: those with j * w + i < n. */
static inline unsigned lanes_in(uint32_t n, uint32_t w, uint32_t i) {
    unsigned j = 0;
    while (j < NIB_LANES && (uint64_t)j * w + i < n) j++;
    return j;
}

static inline int nib_plenty(const nib_coder *k, ptrdiff_t symbols) { return k->end - k->p >= 2 * symbols; }

/* Writes the recorded symbols backwards so that the stream ends at `end`; returns its start, or NULL if it would pass `limit`. */
uint8_t *nib_flush(const nib_coder *k, uint8_t *limit, uint8_t *end);
/* Opens a stream; it must be used up exactly, see nib_done. */
static inline void nib_open(nib_coder *k, const uint8_t *p, size_t n) {
    *k = (nib_coder){.p = p, .end = p + n};
    if (n < 4 * NIB_LANES) { k->p = k->end + 1; return; }
    for (int i = 0; i < NIB_LANES; i++, k->p += 4) k->x[i] = k->p[0] | (uint32_t)k->p[1] << 8 | (uint32_t)k->p[2] << 16 | (uint32_t)k->p[3] << 24;
}
static inline int nib_done(const nib_coder *k) {
    uint32_t d = 0;
    for (int i = 0; i < NIB_LANES; i++) d |= k->x[i] ^ NIB_LOW;
    return !d && k->p == k->end;
}
#endif
