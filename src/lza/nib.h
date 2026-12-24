/* Adaptive 4-bit symbols with rANS. Private to the library.
   A model holds 15 cumulative counts out of 32768 in c[1..15] and the number of updates, up to 15, in c[0]. Each symbol is coded with the
   mean of two models; both then move towards it, at 1/2, 1/4, ... down to their own final rate.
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

enum { NIB_FLOOR = 12, NIB_BITS = 15, NIB_LOW = 1 << 16 };
typedef struct { uint16_t c[16]; } nib;

typedef struct { uint16_t start, freq; } nib_rec;
typedef struct {
    nib_rec *rec;               /* encoder: what to code, in order */
    size_t n;
    uint32_t x;                 /* decoder */
    const uint8_t *p, *end;
    int bad;                    /* read past the end */
} nib_coder;

static inline void nib_init(void *v, size_t bytes) {
    nib *m = v;
    for (size_t i = 0; i < 16; i++) m->c[i] = (uint16_t)(i * 2048);
    for (size_t have = sizeof *m; have < bytes; have *= 2) memcpy((uint8_t *)v + have, v, have < bytes - have ? have : bytes - have);
}

/* Targets of the update for each symbol. */
extern const uint16_t nib_target[16][16];

static inline void nib_refill(nib_coder *k) {
    if (k->x < NIB_LOW) {
        if (k->end - k->p >= 2) k->x = k->x << 16 | k->p[0] | (uint32_t)k->p[1] << 8;
        else k->x = NIB_LOW, k->bad = 1;
        k->p += 2;
    }
}

/* Codes one symbol: decodes it if `enc` is 0, else records s. ra, rb: final rates. */
static inline unsigned nib_code(nib_coder *k, int enc, nib *a, int ra, nib *b, int rb, unsigned s) {
    unsigned na = a->c[0], nb = b->c[0];
#ifdef NIB_NEON
    uint16x8_t a0 = vsetq_lane_u16(0, vld1q_u16(a->c), 0), a1 = vld1q_u16(a->c + 8);
    uint16x8_t b0 = vsetq_lane_u16(0, vld1q_u16(b->c), 0), b1 = vld1q_u16(b->c + 8);
    uint16x8_t m0 = vhaddq_u16(a0, b0), m1 = vhaddq_u16(a1, b1);
    uint16_t mean[17];
    vst1q_u16(mean, m0);
    vst1q_u16(mean + 8, m1);
    mean[16] = 32768;
    if (!enc) {
        uint16x8_t v = vdupq_n_u16((uint16_t)(k->x & 32767));
        uint8x16_t le = vcombine_u8(vmovn_u16(vcleq_u16(m0, v)), vmovn_u16(vcleq_u16(m1, v)));
        uint64_t q = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(le), 4)), 0);
        s = (unsigned)(63 - __builtin_clzll(q)) >> 2;
    }
#else
    uint16_t mean[17];
    mean[0] = 0;
    for (int i = 1; i < 16; i++) mean[i] = (uint16_t)((a->c[i] + b->c[i]) >> 1);
    mean[16] = 32768;
    if (!enc) {
        unsigned v = k->x & 32767;
        for (s = 15; mean[s] > v; s--) {}
    }
#endif
    unsigned lo = mean[s], f = mean[s + 1] - lo;
    if (enc) k->rec[k->n++] = (nib_rec){(uint16_t)lo, (uint16_t)f};
    else {
        k->x = f * (k->x >> NIB_BITS) + (k->x & 32767) - lo;
        nib_refill(k);
    }
    int sa = (int)na + 1 < ra ? (int)na + 1 : ra, sb = (int)nb + 1 < rb ? (int)nb + 1 : rb;
#ifdef NIB_NEON
    int16x8_t t0 = vreinterpretq_s16_u16(vld1q_u16(nib_target[s])), t1 = vreinterpretq_s16_u16(vld1q_u16(nib_target[s] + 8));
    int16x8_t va = vdupq_n_s16((int16_t)-sa), vb = vdupq_n_s16((int16_t)-sb);
#define NIB_MOVE(c, t, r) vreinterpretq_u16_s16(vaddq_s16(vreinterpretq_s16_u16(c), vshlq_s16(vsubq_s16(t, vreinterpretq_s16_u16(c)), r)))
    vst1q_u16(a->c, vsetq_lane_u16((uint16_t)(na + (na < 15)), NIB_MOVE(a0, t0, va), 0));
    vst1q_u16(a->c + 8, NIB_MOVE(a1, t1, va));
    vst1q_u16(b->c, vsetq_lane_u16((uint16_t)(nb + (nb < 15)), NIB_MOVE(b0, t0, vb), 0));
    vst1q_u16(b->c + 8, NIB_MOVE(b1, t1, vb));
#undef NIB_MOVE
#else
    for (int i = 1; i < 16; i++) {      /* >> of a negative value rounds down on every supported compiler */
        a->c[i] = (uint16_t)(a->c[i] + ((nib_target[s][i] - a->c[i]) >> sa));
        b->c[i] = (uint16_t)(b->c[i] + ((nib_target[s][i] - b->c[i]) >> sb));
    }
    a->c[0] = (uint16_t)(na + (na < 15));
    b->c[0] = (uint16_t)(nb + (nb < 15));
#endif
    return s;
}

/* Writes the recorded symbols backwards so that the stream ends at `end`; returns its start, or NULL if it would pass `limit`. */
uint8_t *nib_flush(const nib_coder *k, uint8_t *limit, uint8_t *end);
/* Opens a stream; it must be used up exactly, see nib_done. */
static inline void nib_open(nib_coder *k, const uint8_t *p, size_t n) {
    *k = (nib_coder){.p = p, .end = p + n};
    if (n < 4) { k->x = NIB_LOW; k->bad = 1; return; }
    k->x = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    k->p += 4;
    if (k->x < NIB_LOW) k->bad = 1;
}
static inline int nib_done(const nib_coder *k) { return !k->bad && k->p == k->end && k->x == NIB_LOW; }
#endif
