/* Context-mixing block codec. A predicted match byte costs one binary flag; every other byte is coded bit
   by bit from hashed bit histories, a two-layer logistic mixer and an adaptive probability map.
   Integer arithmetic only, so all platforms agree. The NEON and SSE2 kernels compute exactly what the scalar ones do. */
#include "entropy/cm.h"
#include "lz/lz.h"                       /* lz_read64 */
#include <string.h>
#if defined(__ARM_NEON) && defined(__aarch64__) && !defined(AER_CM_SCALAR)
#include <arm_neon.h>
#define CM_NEON 1
#elif defined(__SSE2__) && !defined(AER_CM_SCALAR)
#include <emmintrin.h>
#define CM_SSE 1
#endif

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define CM_CHECKED 1
#endif
#elif defined(__SANITIZE_ADDRESS__)
#define CM_CHECKED 1
#endif
#ifdef CM_CHECKED                        /* instrumented and fully inlined code takes minutes to compile */
#define INL static inline
#define UNROLL
#else
#define INL static inline __attribute__((always_inline))
#define UNROLL _Pragma("GCC unroll 32")
#endif

enum {
    MAXC = 21, MAXIN = 24,               /* contexts, mixer inputs */
    NSET = 4,                            /* first-layer weight sets */
    LIM = 2816,                          /* logistic domain is [-LIM, LIM), 256 = one nat */
    NFLAG = 8, NFX = NFLAG - 2, FXBITS = 18, TTBITS = 14,
                                                    /* flag predictors */
    RATE = 14,                           /* learning rate of the first layer; 16 would overflow v_errors */
    RUNBITS = 16,                        /* slots of the run predictor */
    NEAR = 32,                           /* reach of realign */
    DEEP = 512,                          /* match length from which one predictor is enough */
    FC = 106                             /* decode cycles per flagged byte, for aer_cm_choose */
};
/* Contexts of each model as a bit mask; the count is a multiple of 4. */
#define CTX0 0x000845u
#define CTX1 0x00174bu
#define CTX2 0x0237dbu
#define CTX3 0x1ff7ffu
/* Contexts whose state maps keep their initial values: for these the counts say it better than an adapted probability. */
#define FIXED 0x0000c7u
static const uint32_t model_t[4] = {CTX0, CTX1, CTX2, CTX3};
/* Planner costs: the averages measured on a quiet M2 Pro plus 15%, because files differ that much. On content of
   tens of megabytes more accesses miss the caches and the TLB: the caller lowers its budget for that. */
static const uint16_t mixed_cost[4] = {1379, 1590, 1989, 2481};
static uint64_t cost(unsigned model, uint64_t flagged, uint64_t mixed)
{
    return flagged * FC + mixed * mixed_cost[model];
}

typedef struct { uint32_t x1, x2, x; const uint8_t *in, *in_end; uint8_t *out, *out_end; int over; } coder;

/* Everything derived from history. Kept in a local copy while a block runs. */
typedef struct {
    uint32_t c4, c8;                     /* last eight bytes */
    uint32_t hs, hl;                     /* rolling hashes of the last 6 and 16 bytes */
    uint32_t word, word1;                /* hash of the current word and of the one before it */
    uint32_t punct;                      /* hash of the non-word bytes of this line */
    uint32_t col, lstart, lprev;         /* column, absolute starts of this and the previous line */
    uint32_t first;                      /* first four bytes of the line */
    uint32_t skel, fptr;                 /* hash of the line with numbers collapsed; the same place in the last line alike */
    uint32_t num, cmp;                   /* digits so far in this number; 1 or 2 once it is above or below the old one */
    uint32_t inq, str, key;              /* inside quotes, hash of the string, hash of the string before the last colon */
    uint32_t mptr, mlen, miss, cool;     /* match: position, length, recent misses, hits until one is forgiven */
    uint32_t brk;                        /* bytes left to look for the match after an insertion or deletion */
} regs;

typedef struct {
    uint16_t sq[2 * LIM];                /* squash(x) for x = i - LIM */
    int16_t st[4096];                    /* stretch(p) for p = 16 i + 8 */
    uint32_t rec[1024];                  /* 2^17 / (2 n + 3) */
    uint8_t nx[2][256];                  /* bit-history automaton: successor by bit and state */
    uint16_t init[256];                  /* starting probability of each state */
    uint8_t word[256], cls[256];         /* cls: 0 newline, 1 blank, 2 digit, 3 lower, 4 upper, 5 high, 6 quote or _, 7 other */
} tables;

struct aer_cm {
    aer_allocator a;
    unsigned cfg, ht_bits, mm_bits, thr;
    uint8_t *ht;                         /* 2^ht_bits bytes: 64-byte lines of four 16-byte slots */
    uint32_t *ms, *ml;                   /* absolute position by hash of the last 6 and 16 bytes */
    uint32_t bias;                       /* absolute position = buffer position + bias; 0 means none */
    int fresh;                           /* no block since the last reset */
    regs r;
    uint64_t nflag, nfull;               /* bytes coded by flag alone and mixed */
    uint64_t *hist;                      /* of the tally being probed for */
    tables t;
    uint32_t sm[MAXC][256];              /* state -> probability | stretch(probability) << 16 */
    int16_t w1[NSET][4096][MAXIN];
    int16_t w2[256][8];
    uint16_t apm[65536][45];
    uint32_t msm[4096];                  /* bit predictor of the match byte: 22-bit probability, 10-bit count */
    uint16_t run[1 << RUNBITS];          /* by word and last two bytes: last byte | its run << 8 | check << 12 */
    uint32_t runp[3 * 16 * 8];           /* bit predictor of that byte, like msm */
    uint16_t o1[65536];                  /* direct order-1 probabilities */
    uint32_t fd[65536];                  /* flag predictor deep inside a match */
    uint16_t f0[256], f1[8192], fx[NFX][1 << FXBITS];
    int16_t fw[8 * 32 * 32][8];          /* by column, predicted and last byte, field state and match length */
    uint32_t tt[1 << TTBITS];            /* absolute position by skel */
};

/* ---- fixed tables ---- */
static void make_states(tables *t)
{
    static const uint8_t bound[6] = {40, 24, 9, 6, 5, 5};
    struct { int n[2], last; } s[256] = {{{0, 0}, 0}};
    int n = 1;
    for (int i = 0; i < n; i++) {
        for (int y = 0; y < 2; y++) {
            int c = s[i].n[y] + 1, o = s[i].n[1 - y];
            if (o > 2) o = (o > 3) + (o > 7) + (o > 15) + (o > 31) + 2 + (o > 12);
            const int lo = c < o ? c : o, hi = bound[lo > 5 ? 5 : lo];
            if (c > hi) c = hi;
            if (o > hi) o = hi;
            const int last = c && o ? y : 0;
            int j = 0;
            while (j < n && !(s[j].n[y] == c && s[j].n[1 - y] == o && s[j].last == last)) j++;
            if (j == n) { s[n].n[y] = c; s[n].n[1 - y] = o; s[n++].last = last; }
            t->nx[y][i] = (uint8_t)j;
        }
        t->init[i] = (uint16_t)((uint32_t)(s[i].n[1] * 6 + 1) * 65536u / (uint32_t)(6 * (s[i].n[0] + s[i].n[1]) + 2));
    }
}
static void make_tables(tables *t)
{
    uint64_t e = 1u << 30;               /* e^(-i/256) in Q30 */
    for (int i = 0; i <= LIM; i++) {
        const uint32_t p = (uint32_t)((e * 65536 + ((1u << 30) + e) / 2) / ((1u << 30) + e));
        t->sq[LIM - i] = (uint16_t)p;
        if (i < LIM) t->sq[LIM + i] = (uint16_t)(65536 - p);
        e = (e * 4278222862u + (1u << 31)) >> 32;       /* times e^(-1/256) */
    }
    for (int i = 0, x = 0; i < 4096; i++) {
        while (t->sq[x] < 16 * i + 8) x++;
        t->st[i] = (int16_t)(x - LIM);
    }
    for (uint32_t i = 0; i < 1024; i++) t->rec[i] = (1u << 17) / (2 * i + 3);
    for (uint32_t c = 0; c < 256; c++)
        t->word[c] = c - '0' < 10u || (c | 32) - 'a' < 26u || c == '_' || c >= 128;
    for (uint32_t c = 0; c < 256; c++)
        t->cls[c] = c == '\n' ? 0 : c <= 32 ? 1 : c - '0' < 10u ? 2 : c - 'a' < 26u ? 3 : c - 'A' < 26u ? 4 : c >= 128 ? 5
                  : c == '"' || c == '\'' || c == '_' ? 6 : 7;
    make_states(t);
}
INL uint32_t squash(const tables *t, int x) { return t->sq[x + LIM]; }
INL int stretch(const tables *t, uint32_t p16) { return t->st[p16 >> 4]; }
INL uint32_t pair(const tables *t, uint32_t p16) { return p16 | (uint32_t)stretch(t, p16) << 16; }
INL uint64_t lane(int v, int i) { return (uint64_t)(uint16_t)v << (16 * i); }

INL void counter_up(const tables *t, uint32_t *s, int y)       /* rate 1/(n + 1.5), n <= 1023 */
{
    const uint32_t v = *s, n = v & 1023;
    int32_t p = (int32_t)(v >> 10);
    p += (int32_t)(((int64_t)((y << 22) - p) * t->rec[n]) >> 16);
    *s = (uint32_t)p << 10 | (n < 1023 ? n + 1 : n);
}
INL void shift_up(uint16_t *s, int y, int rate) { *s = (uint16_t)(*s + (((-y & 65535) - *s) >> rate)); }

#ifndef CM_ACCOUNT                       /* hook for research/entropy/backends.c */
#define CM_ACCOUNT(y, p) ((void)0)
#endif
/* ---- binary arithmetic coder; p = P(1) in 0..65535 ---- */
INL void enc_bit(coder *c, uint32_t y, uint32_t p)
{
    CM_ACCOUNT(y, p);
    const uint32_t mid = c->x1 + (uint32_t)(((uint64_t)(c->x2 - c->x1) * p) >> 16);
    if (y) c->x2 = mid; else c->x1 = mid + 1;
    while (((c->x1 ^ c->x2) >> 24) == 0) {
        if (c->out == c->out_end) c->over = 1; else *c->out++ = (uint8_t)(c->x2 >> 24);
        c->x1 <<= 8; c->x2 = c->x2 << 8 | 255;
    }
}
INL uint32_t next_byte(coder *c) { if (c->in < c->in_end) return *c->in++; c->over++; return 0; }
INL uint32_t dec_bit(coder *c, uint32_t p)
{
    const uint32_t mid = c->x1 + (uint32_t)(((uint64_t)(c->x2 - c->x1) * p) >> 16);
    const uint32_t y = c->x <= mid;
    if (y) c->x2 = mid; else c->x1 = mid + 1;
    while (((c->x1 ^ c->x2) >> 24) == 0) {
        c->x1 <<= 8; c->x2 = c->x2 << 8 | 255; c->x = c->x << 8 | next_byte(c);
    }
    return y;
}

/* The shortest tail that lands in [x1, x2] when followed by zero bytes: returns its length, sets its value. */
static int coder_tail(const coder *c, uint32_t *v)
{
    for (int k = 0;; k++) {
        const uint64_t unit = (uint64_t)1 << (32 - 8 * k), t = (c->x1 + unit - 1) / unit * unit;
        if (t <= c->x2) { *v = (uint32_t)t; return k; }  /* at the latest for k = 4, where t = x1 */
    }
}

/* ---- mixer: inputs in the logistic domain, weights Q14 ----
   Inputs travel in registers: assembling them from narrow stores would defeat store forwarding. */
INL int clampx(int32_t s) { return s > LIM - 1 ? LIM - 1 : s < -LIM ? -LIM : (int)s; }
#ifdef CM_NEON
typedef int16x8_t vec8;
INL vec8 v_join(uint64_t lo, uint64_t hi) { return vcombine_s16(vcreate_s16(lo), vcreate_s16(hi)); }
INL uint64_t v_low(vec8 v) { return vgetq_lane_u64(vreinterpretq_u64_s16(v), 0); }
INL uint64_t v_high(vec8 v) { return vgetq_lane_u64(vreinterpretq_u64_s16(v), 1); }
INL vec8 v_load(const int16_t *p) { return vld1q_s16(p); }
INL void v_store(int16_t *p, vec8 v) { vst1q_s16(p, v); }
/* Four 32-bit words. */
INL vec8 v_quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    const uint32x4_t z = vdupq_n_u32(0);
    const uint32x4_t ab = vzip1q_u32(vsetq_lane_u32(a, z, 0), vsetq_lane_u32(b, z, 0));
    const uint32x4_t cd = vzip1q_u32(vsetq_lane_u32(c, z, 0), vsetq_lane_u32(d, z, 0));
    return vreinterpretq_s16_u64(vzip1q_u64(vreinterpretq_u64_u32(ab), vreinterpretq_u64_u32(cd)));
}
INL vec8 v_even(vec8 a, vec8 b) { return vuzp1q_s16(a, b); }
INL vec8 v_odd(vec8 a, vec8 b) { return vuzp2q_s16(a, b); }
/* The upper halves of four words, then lo. */
INL vec8 v_odd_join(vec8 a, uint64_t lo) { return vcombine_s16(vshrn_n_s32(vreinterpretq_s32_s16(a), 16), vcreate_s16(lo)); }
/* p + ((m - p) >> 7) in unsigned lanes, for m = 0 or 65535 */
INL vec8 v_shift7(vec8 p, uint32_t m)
{
    const uint16x8_t d = vhsubq_u16(vdupq_n_u16((uint16_t)m), vreinterpretq_u16_s16(p));
    return vsraq_n_s16(p, vreinterpretq_s16_u16(d), 6);
}
INL vec8 v_train(vec8 w, vec8 x, vec8 e) { return vqaddq_s16(w, vqrdmulhq_s16(x, e)); }
INL vec8 v_dup(int e) { return vdupq_n_s16((int16_t)e); }
/* ((target - sq[k]) * rate) >> 5 for the four 16-bit sq in s, target = 0 or 65536; then one lane for a whole row. */
INL vec8 v_errors(int target, uint32_t s0, uint32_t s1, uint32_t s2, uint32_t s3, int rate)
{
    const uint32x4_t s = vreinterpretq_u32_s16(v_quad(s0, s1, s2, s3));
    const int32x4_t e = vmlsq_n_s32(vdupq_n_s32(target * rate), vreinterpretq_s32_u32(s), rate);
    return vcombine_s16(vshrn_n_s32(e, 5), vdup_n_s16(0));
}
INL vec8 v_lane(vec8 e, int k)
{
    return k == 0 ? vdupq_laneq_s16(e, 0) : k == 1 ? vdupq_laneq_s16(e, 1) : k == 2 ? vdupq_laneq_s16(e, 2) : vdupq_laneq_s16(e, 3);
}
/* 8 slots of 16 bytes <-> 16 rows of 8 bytes */
INL void rows_in(uint8_t *const *sl, uint64_t *row)
{
    uint8x16_t a[8], b[8];
    UNROLL for (int i = 0; i < 8; i++) a[i] = vld1q_u8(sl[i]);
    UNROLL for (int r = 0; r < 3; r++) {         /* each round interleaves by one more bit of the context number, highest first */
        UNROLL for (int i = 0; i < 4; i++) { b[2 * i] = vzip1q_u8(a[i], a[i + 4]); b[2 * i + 1] = vzip2q_u8(a[i], a[i + 4]); }
        UNROLL for (int i = 0; i < 8; i++) a[i] = b[i];
    }
    UNROLL for (int i = 0; i < 8; i++) vst1q_u64(row + 2 * i, vreinterpretq_u64_u8(a[i]));
}
INL void rows_out(uint8_t *const *sl, const uint64_t *row)
{
    uint8x16_t a[8], b[8];
    UNROLL for (int i = 0; i < 8; i++) a[i] = vreinterpretq_u8_u64(vld1q_u64(row + 2 * i));
    UNROLL for (int r = 0; r < 3; r++) {
        UNROLL for (int i = 0; i < 4; i++) { b[i] = vuzp1q_u8(a[2 * i], a[2 * i + 1]); b[i + 4] = vuzp2q_u8(a[2 * i], a[2 * i + 1]); }
        UNROLL for (int i = 0; i < 8; i++) a[i] = b[i];
    }
    /* Each round sorts by one more bit of the context number, lowest first. */
    UNROLL for (int i = 0; i < 8; i++) vst1q_u8(sl[i], a[i]);
}
/* Dot products of four rows of n inputs; clamped results in lanes 0..3, the rest 0. */
INL vec8 v_dot4(const vec8 *x, vec8 w[4][MAXIN / 8], int n)
{
    int32x4_t a[4];
    UNROLL for (int k = 0; k < 4; k++) {
        a[k] = vmull_s16(vget_low_s16(x[0]), vget_low_s16(w[k][0]));
        UNROLL for (int i = 4; i < n; i += 4)
            a[k] = i & 4 ? vmlal_high_s16(a[k], x[i / 8], w[k][i / 8])
                         : vmlal_s16(a[k], vget_low_s16(x[i / 8]), vget_low_s16(w[k][i / 8]));
    }
    const int32x4_t s = vpaddq_s32(vpaddq_s32(a[0], a[1]), vpaddq_s32(a[2], a[3]));
    const int16x4_t t = vmin_s16(vmax_s16(vqshrn_n_s32(s, 14), vdup_n_s16(-LIM)), vdup_n_s16(LIM - 1));
    return vcombine_s16(t, vdup_n_s16(0));
}
INL int v_dot(vec8 x, vec8 w)
{
    const int32x4_t a = vmlal_high_s16(vmull_s16(vget_low_s16(x), vget_low_s16(w)), x, w);
    return clampx(vaddvq_s32(a) >> 14);
}
#elif defined(CM_SSE)
typedef __m128i vec8;
INL vec8 v_join(uint64_t lo, uint64_t hi) { return _mm_set_epi64x((long long)hi, (long long)lo); }
INL uint64_t v_low(vec8 v) { return (uint64_t)_mm_cvtsi128_si64(v); }
INL uint64_t v_high(vec8 v) { return (uint64_t)_mm_cvtsi128_si64(_mm_unpackhi_epi64(v, v)); }
INL vec8 v_load(const int16_t *p) { return _mm_loadu_si128((const __m128i *)(const void *)p); }
INL void v_store(int16_t *p, vec8 v) { _mm_storeu_si128((__m128i *)(void *)p, v); }
INL vec8 v_quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    return _mm_unpacklo_epi64(_mm_unpacklo_epi32(_mm_cvtsi32_si128((int)a), _mm_cvtsi32_si128((int)b)),
                              _mm_unpacklo_epi32(_mm_cvtsi32_si128((int)c), _mm_cvtsi32_si128((int)d)));
}
INL vec8 v_odd(vec8 a, vec8 b) { return _mm_packs_epi32(_mm_srai_epi32(a, 16), _mm_srai_epi32(b, 16)); }
INL vec8 v_even(vec8 a, vec8 b) { return v_odd(_mm_slli_epi32(a, 16), _mm_slli_epi32(b, 16)); }
INL vec8 v_odd_join(vec8 a, uint64_t lo) { const vec8 t = _mm_srai_epi32(a, 16); return _mm_unpacklo_epi64(_mm_packs_epi32(t, t), v_join(lo, 0)); }
/* (m - p) >> 1 = average of m and ~p, less 2^15 */
INL vec8 v_shift7(vec8 p, uint32_t m)
{
    const vec8 one = _mm_set1_epi16(-1), d = _mm_avg_epu16(_mm_set1_epi16((int16_t)(uint16_t)m), _mm_xor_si128(p, one));
    return _mm_add_epi16(p, _mm_srai_epi16(_mm_xor_si128(d, _mm_set1_epi16(-32768)), 6));
}
/* (x e + 2^14) >> 15 from the halves of the product; |e| < 2^15, so the result fits */
INL vec8 v_train(vec8 w, vec8 x, vec8 e)
{
    const vec8 hi = _mm_mulhi_epi16(x, e), lo = _mm_srli_epi16(_mm_mullo_epi16(x, e), 14);
    const vec8 r = _mm_srli_epi16(_mm_add_epi16(lo, _mm_set1_epi16(1)), 1);        /* 0, 1 or 2 */
    return _mm_adds_epi16(w, _mm_add_epi16(_mm_add_epi16(hi, hi), r));
}
INL vec8 v_dup(int e) { return _mm_set1_epi16((int16_t)e); }
INL vec8 v_errors(int target, uint32_t s0, uint32_t s1, uint32_t s2, uint32_t s3, int rate)
{
    const int e0 = ((target - (int)s0) * rate) >> 5, e1 = ((target - (int)s1) * rate) >> 5;
    const int e2 = ((target - (int)s2) * rate) >> 5, e3 = ((target - (int)s3) * rate) >> 5;
    return v_join(lane(e0, 0) | lane(e1, 1) | lane(e2, 2) | lane(e3, 3), 0);
}
INL vec8 v_lane(vec8 e, int k)
{
    const vec8 t = k == 0 ? _mm_shufflelo_epi16(e, 0) : k == 1 ? _mm_shufflelo_epi16(e, 0x55) : k == 2 ? _mm_shufflelo_epi16(e, 0xaa)
                                                                                              : _mm_shufflelo_epi16(e, 0xff);
    return _mm_unpacklo_epi64(t, t);
}
INL void rows_in(uint8_t *const *sl, uint64_t *row)
{
    vec8 a[8], b[8];
    UNROLL for (int i = 0; i < 8; i++) a[i] = _mm_loadu_si128((const vec8 *)(const void *)sl[i]);
    UNROLL for (int r = 0; r < 3; r++) {         /* each round interleaves by one more bit of the context number, highest first */
        UNROLL for (int i = 0; i < 4; i++) { b[2 * i] = _mm_unpacklo_epi8(a[i], a[i + 4]); b[2 * i + 1] = _mm_unpackhi_epi8(a[i], a[i + 4]); }
        UNROLL for (int i = 0; i < 8; i++) a[i] = b[i];
    }
    UNROLL for (int i = 0; i < 8; i++) _mm_storeu_si128((vec8 *)(void *)(row + 2 * i), a[i]);
}
INL void rows_out(uint8_t *const *sl, const uint64_t *row)
{
    const vec8 m = _mm_set1_epi16(255);
    vec8 a[8], b[8];
    UNROLL for (int i = 0; i < 8; i++) a[i] = _mm_loadu_si128((const vec8 *)(const void *)(row + 2 * i));
    UNROLL for (int r = 0; r < 3; r++) {
        UNROLL for (int i = 0; i < 4; i++) {
            b[i] = _mm_packus_epi16(_mm_and_si128(a[2 * i], m), _mm_and_si128(a[2 * i + 1], m));
            b[i + 4] = _mm_packus_epi16(_mm_srli_epi16(a[2 * i], 8), _mm_srli_epi16(a[2 * i + 1], 8));
        }
        UNROLL for (int i = 0; i < 8; i++) a[i] = b[i];
    }
    UNROLL for (int i = 0; i < 8; i++) _mm_storeu_si128((vec8 *)(void *)sl[i], a[i]);
}
/* pmaddwd sums neighbouring products, which cannot overflow because |x| <= 2816 */
INL vec8 v_dot4(const vec8 *x, vec8 w[4][MAXIN / 8], int n)
{
    vec8 a[4];
    UNROLL for (int k = 0; k < 4; k++) {
        a[k] = _mm_madd_epi16(x[0], w[k][0]);
        UNROLL for (int i = 8; i < n; i += 8) a[k] = _mm_add_epi32(a[k], _mm_madd_epi16(x[i / 8], w[k][i / 8]));
    }
    const vec8 p = _mm_unpacklo_epi32(a[0], a[1]), q = _mm_unpackhi_epi32(a[0], a[1]);
    const vec8 r = _mm_unpacklo_epi32(a[2], a[3]), s = _mm_unpackhi_epi32(a[2], a[3]);
    const vec8 t = _mm_add_epi32(_mm_add_epi32(_mm_unpacklo_epi64(p, r), _mm_unpackhi_epi64(p, r)),
                                 _mm_add_epi32(_mm_unpacklo_epi64(q, s), _mm_unpackhi_epi64(q, s)));
    const vec8 u = _mm_packs_epi32(_mm_srai_epi32(t, 14), _mm_setzero_si128());
    return _mm_min_epi16(_mm_max_epi16(u, _mm_set1_epi16(-LIM)), _mm_set1_epi16(LIM - 1));
}
INL int v_dot(vec8 x, vec8 w)
{
    vec8 a = _mm_madd_epi16(x, w);
    a = _mm_add_epi32(a, _mm_shuffle_epi32(a, 0x4e));
    a = _mm_add_epi32(a, _mm_shuffle_epi32(a, 0xb1));
    return clampx(_mm_cvtsi128_si32(a) >> 14);
}
#else
typedef struct { int16_t e[8]; } vec8;
#define EACH(expr) vec8 r; for (int i = 0; i < 8; i++) r.e[i] = (int16_t)(expr); return r
INL vec8 v_join(uint64_t lo, uint64_t hi) { EACH(i < 4 ? lo >> 16 * i : hi >> 16 * (i - 4)); }
INL uint64_t v_low(vec8 v) { return lane(v.e[0], 0) | lane(v.e[1], 1) | lane(v.e[2], 2) | lane(v.e[3], 3); }
INL uint64_t v_high(vec8 v) { return lane(v.e[4], 0) | lane(v.e[5], 1) | lane(v.e[6], 2) | lane(v.e[7], 3); }
INL vec8 v_load(const int16_t *p) { EACH(p[i]); }
INL void v_store(int16_t *p, vec8 v) { for (int i = 0; i < 8; i++) p[i] = v.e[i]; }
INL vec8 v_quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return v_join(a | (uint64_t)b << 32, c | (uint64_t)d << 32); }
INL vec8 v_even(vec8 a, vec8 b) { EACH(i < 4 ? a.e[2 * i] : b.e[2 * i - 8]); }
INL vec8 v_odd(vec8 a, vec8 b) { EACH(i < 4 ? a.e[2 * i + 1] : b.e[2 * i - 7]); }
INL vec8 v_odd_join(vec8 a, uint64_t lo) { EACH(i < 4 ? (uint64_t)a.e[2 * i + 1] : lo >> 16 * (i - 4)); }
INL vec8 v_shift7(vec8 p, uint32_t m) { EACH((uint16_t)p.e[i] + (((int)m - (uint16_t)p.e[i]) >> 7)); }
INL int sat16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
INL vec8 v_train(vec8 w, vec8 x, vec8 e) { EACH(sat16(w.e[i] + ((x.e[i] * e.e[i] + (1 << 14)) >> 15))); }
INL vec8 v_dup(int e) { EACH(e); }
INL vec8 v_errors(int target, uint32_t s0, uint32_t s1, uint32_t s2, uint32_t s3, int rate)
{
    const uint32_t s[4] = {s0, s1, s2, s3};
    EACH(i < 4 ? ((target - (int)s[i]) * rate) >> 5 : 0);
}
INL vec8 v_lane(vec8 e, int k) { EACH(e.e[k]); }
INL void rows_in(uint8_t *const *sl, uint64_t *row)
{
    for (int n = 0; n < 16; n++) {
        uint64_t v = 0;
        for (int i = 0; i < 8; i++) v |= (uint64_t)sl[i][n] << 8 * i;
        row[n] = v;
    }
}
INL void rows_out(uint8_t *const *sl, const uint64_t *row)
{
    for (int n = 0; n < 16; n++) for (int i = 0; i < 8; i++) sl[i][n] = (uint8_t)(row[n] >> 8 * i);
}
INL int v_dot(vec8 x, vec8 w)
{
    int32_t s = 0;
    for (int i = 0; i < 8; i++) s += x.e[i] * w.e[i];
    return clampx(s >> 14);
}
INL vec8 v_dot4(const vec8 *x, vec8 w[4][MAXIN / 8], int n)
{
    uint64_t v = 0;
    for (int k = 0; k < 4; k++) {
        int32_t s = 0;
        for (int i = 0; i < n; i++) s += x[i / 8].e[i % 8] * w[k][i / 8].e[i % 8];
        v |= lane(clampx(s >> 14), k);
    }
    return v_join(v, 0);
}
#endif
/* Shared by all: sums of |x| stay below 2^16 for every model, so 32-bit sums cannot overflow, and training is
   w += (x e + 2^14) >> 15, saturating, with |e| < 2^15. */

/* ---- memory ---- */
static size_t body_size(unsigned ht_bits, unsigned mm_bits) { return ((size_t)1 << ht_bits) + ((size_t)8 << mm_bits); }
static unsigned mm_bits_for(unsigned ht_bits) { return ht_bits > 24 ? 22 : ht_bits - 2; }
size_t aer_cm_memory(unsigned cfg)
{
    if (cfg >> 6 || (cfg & 15) > 11) return 0;
    const unsigned hb = 16 + (cfg & 15);
    return sizeof(aer_cm) + body_size(hb, mm_bits_for(hb)) + 128;
}
unsigned aer_cm_size_code(uint64_t n)
{
    unsigned c = 0;
    while (c < 10 && ((uint64_t)1 << (16 + c)) < n * 4) c++;
    return c;
}
void aer_cm_reset(aer_cm *z)
{
    static const int16_t tail[4] = {6000, 1400, 3700, 2000};
    const int nc = __builtin_popcount(model_t[z->cfg >> 4]);
    memset(z->ht, 0, body_size(z->ht_bits, z->mm_bits));     /* also clears ms and ml, which follow it */
    memset(&z->r, 0, sizeof z->r);
    memset(z->tt, 0, sizeof z->tt);
    z->nflag = z->nfull = 0;
    z->fresh = 1;
    for (int i = 0; i < MAXC; i++) for (int j = 0; j < 256; j++) z->sm[i][j] = pair(&z->t, z->t.init[j]);
    for (int j = 0; j < MAXIN; j++) z->w1[0][0][j] = j < nc ? 3700 : j < nc + 4 ? tail[j - nc] : 0;
    for (int i = 1; i < NSET * 4096; i++) memcpy(z->w1[i >> 12][i & 4095], z->w1[0][0], sizeof z->w1[0][0]);
    for (int i = 0; i < 256; i++) for (int j = 0; j < 8; j++) z->w2[i][j] = j < NSET ? 4096 : 0;
    for (int j = 0; j < 45; j++) z->apm[0][j] = (uint16_t)squash(&z->t, j < 44 ? (j - 22) * 128 : LIM - 1);
    for (int i = 1; i < 65536; i++) memcpy(z->apm[i], z->apm[0], sizeof z->apm[0]);
    for (int i = 0; i < 4096; i++) z->msm[i] = 0x80000000u;
    memset(z->run, 0, sizeof z->run);
    for (int i = 0; i < 384; i++) z->runp[i] = 0xc0000000u;
    for (int i = 0; i < 65536; i++) { z->o1[i] = 0x8000; z->fd[i] = 0xff000000u; }
    for (int i = 0; i < 256; i++) z->f0[i] = 0xc000;
    for (int i = 0; i < 8192; i++) z->f1[i] = 0xf000;
    for (int k = 0; k < NFX; k++) for (int i = 0; i < 1 << FXBITS; i++) z->fx[k][i] = 0xd000;
    for (int i = 0; i < 8 * 32 * 32; i++) for (int k = 0; k < NFLAG; k++) z->fw[i][k] = k ? 2340 : 8192;
}
aer_cm *aer_cm_new(const aer_allocator *a, unsigned cfg)
{
    const size_t m = aer_cm_memory(cfg);
    aer_cm *z = m ? aer_alloc(a, m) : NULL;
    if (!z) return NULL;
    z->a = *a;
    z->cfg = cfg; z->thr = 242;
    z->ht_bits = 16 + (cfg & 15);
    z->mm_bits = mm_bits_for(z->ht_bits);
    z->ht = (uint8_t *)(((uintptr_t)(z + 1) + 127) & ~(uintptr_t)127);
    z->ms = (uint32_t *)(void *)(z->ht + ((size_t)1 << z->ht_bits));
    z->ml = z->ms + ((size_t)1 << z->mm_bits);
    make_tables(&z->t);
    aer_cm_reset(z);
    return z;
}
void aer_cm_free(aer_cm *z)
{
    if (!z) return;
    const aer_allocator a = z->a;
    aer_dealloc(&a, z);
}
void aer_cm_copy(aer_cm *to, const aer_cm *from)
{
    uint8_t *ht = to->ht;
    uint32_t *ms = to->ms, *ml = to->ml;
    memcpy(to, from, sizeof *to);
    to->ht = ht; to->ms = ms; to->ml = ml;
    memcpy(ht, from->ht, body_size(from->ht_bits, from->mm_bits));    /* ms and ml follow ht */
}
void aer_cm_slide(aer_cm *z, uint32_t delta) { z->bias += delta; }
void aer_cm_threshold(aer_cm *z, unsigned thr) { z->thr = thr > 255 ? 255 : thr; }
int aer_cm_model(aer_cm *z, unsigned model)
{
    if (model > 3) return 0;
    z->cfg = (z->cfg & 15) | model << 4;
    aer_cm_reset(z);
    return 1;
}

/* ---- hashed slots ---- */
INL uint32_t mix32(uint32_t h) { h ^= h >> 15; h *= 0x9E3779B1u; return h ^ h >> 13; }
/* A slot is a check byte and the 15 states of a nibble tree. Of the four slots in a line take the one whose
   check matches, else the one with the smallest root state, cleared; ties go to the first in probe order.
   Written without branches because the outcome is not predictable. A key holds the root state + 1 (0 for a match)
   in the high byte, the place in probe order in bits 6..7 and the slot's offset in bits 4..5. */
INL uint8_t *slot(uint8_t *ht, uint32_t mask, uint32_t h)
{
    uint8_t *l = ht + (size_t)((h >> 10) & mask) * 64;
    const uint32_t chk = h & 255, first = (h >> 8) & 3;
#if defined(CM_NEON) || defined(CM_SSE)
    static const uint16_t order[4][4] = {{0x00, 0x50, 0xa0, 0xf0}, {0x40, 0x10, 0xe0, 0xb0},
                                         {0x80, 0xd0, 0x20, 0x70}, {0xc0, 0x90, 0x60, 0x30}};
#endif
#ifdef CM_NEON
    const uint16x8_t a = vzip1q_u16(vreinterpretq_u16_u8(vld1q_u8(l)), vreinterpretq_u16_u8(vld1q_u8(l + 16)));
    const uint16x8_t b = vzip1q_u16(vreinterpretq_u16_u8(vld1q_u8(l + 32)), vreinterpretq_u16_u8(vld1q_u8(l + 48)));
    const uint16x4_t v = veor_u16(vget_low_u16(vreinterpretq_u16_u32(vzip1q_u32(vreinterpretq_u32_u16(a), vreinterpretq_u32_u16(b)))),
                                  vdup_n_u16((uint16_t)chk));
    const uint16x4_t miss = vtst_u16(v, vdup_n_u16(255));
    const uint32_t best = vminv_u16(vorr_u16(vand_u16(vsub_u16(vorr_u16(v, vdup_n_u16(255)), miss), miss), vld1_u16(order[first])));
    uint8_t *s = l + (best & 0x30);
    const uint8x16_t keep = vdupq_n_u8((uint8_t)(0 - (best < 256)));
    vst1q_u8(s, vsetq_lane_u8((uint8_t)chk, vandq_u8(vld1q_u8(s), keep), 0));
#elif defined(CM_SSE)
    const __m128i *const m = (const __m128i *)(const void *)l, low = _mm_set1_epi16(255), top = _mm_set1_epi16(-32768);
    const __m128i a = _mm_unpacklo_epi16(_mm_loadu_si128(m), _mm_loadu_si128(m + 1));
    const __m128i b = _mm_unpacklo_epi16(_mm_loadu_si128(m + 2), _mm_loadu_si128(m + 3));
    const __m128i v = _mm_unpacklo_epi32(a, b);
    const __m128i hit = _mm_cmpeq_epi16(_mm_and_si128(v, low), _mm_set1_epi16((int16_t)chk));
    __m128i k = _mm_andnot_si128(hit, _mm_add_epi16(_mm_or_si128(v, low), _mm_set1_epi16(1)));
    k = _mm_xor_si128(_mm_or_si128(k, _mm_loadl_epi64((const __m128i *)(const void *)order[first])), top);     /* for the signed minimum */
    k = _mm_min_epi16(k, _mm_shufflelo_epi16(k, 0x4e));
    k = _mm_min_epi16(k, _mm_shufflelo_epi16(k, 0xb1));
    const uint32_t best = ((uint32_t)_mm_cvtsi128_si32(k) ^ 0x8000) & 0xffff;
    uint8_t *s = l + (best & 0x30);
    __m128i n = _mm_and_si128(_mm_loadu_si128((const __m128i *)(const void *)s), _mm_set1_epi8((char)(0 - (best < 256))));
    n = _mm_or_si128(_mm_andnot_si128(_mm_cvtsi32_si128(255), n), _mm_cvtsi32_si128((int)chk));
    _mm_storeu_si128((__m128i *)(void *)s, n);
#else
    uint32_t best = 0xffffffffu;
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t o = (first ^ i) * 16, key = (l[o] == chk ? 0 : (l[o + 1] + 1u) << 8) | i << 6 | o;
        best = key < best ? key : best;
    }
    uint8_t *s = l + (best & 0x30);
    const uint8_t keep = (uint8_t)(0 - (best < 256));
    for (int i = 1; i < 16; i++) s[i] &= keep;
    s[0] = (uint8_t)chk;
#endif
    return s;
}

/* ---- history registers and contexts ---- */
INL uint32_t roll(uint32_t h, int s, uint32_t c) { return h * (0x2F0B4C47u << s) + c + 1; }
INL int is_digit(uint32_t c) { return c - '0' < 10u; }
INL uint32_t str_add(uint32_t h, uint32_t c) { return (h + c + 1) * 0x2F0B4C47u; }
/* apos = absolute position after c. The field pointer is looked up after every non-word byte and runs along
   while the text agrees, and through numbers whatever their digits. Returns the entry that apos goes into, or NULL. */
INL uint32_t *push(aer_cm *z, regs *r, uint32_t c, uint32_t apos, const uint8_t *base, uint32_t lo)
{
    const int digit = is_digit(c) || (r->num && (c | 32) - 'a' < 6u);
    const uint32_t str = str_add(r->str, c), old = r->fptr ? base[r->fptr - z->bias] : 256;
    r->hs = roll(r->hs, 6, c);           /* bytes older than 6 and 16 shift out */
    r->hl = roll(r->hl, 2, c);
    r->c8 = r->c8 << 8 | r->c4 >> 24;
    r->c4 = r->c4 << 8 | c;
    r->first = r->col < 4 ? r->first << 8 | c : r->first;
    r->col++;
    r->skel = digit && r->num ? r->skel : str_add(r->skel, digit ? '0' : c);
    if (z->t.word[c]) {
        r->word = str_add(r->word, c);
        r->str = r->inq ? str : r->str;
        r->cmp = !digit ? 0 : old == 256 || r->cmp ? r->cmp : (c > old) + (c < old) * 2u;
        r->num = digit ? r->num + 1 : 0;
        r->fptr = old != 256 && (digit || old == c) ? r->fptr + 1 : 0;
        return NULL;
    }
    r->num = r->cmp = 0;
    if (r->word) { r->word1 = r->word; r->word = 0; }
    r->punct = (r->punct + c + 1) * 0x3D4D51CBu;
    if (c == '"') { r->inq ^= 1; if (r->inq) r->str = 0; }
    else if (r->inq) r->str = str;
    else if (c == ':') r->key = r->str;
    if (c == '\n') {
        r->lprev = r->lstart; r->lstart = apos;
        r->col = r->punct = r->first = r->skel = r->inq = r->str = r->key = 0;
    }
    uint32_t *e = &z->tt[r->skel * 0x9E3779B1u >> (32 - TTBITS)];
    r->fptr = *e && apos - *e - 1 < apos - z->bias - lo ? *e : 0;
    return e;
}
/* 0 = no number, 1 = in one that equals the old one so far, 2 = in one that differs, 3 = the old line has one here */
INL uint32_t field_state(const regs *r, uint32_t o) { return r->num ? 1 + (r->cmp > 0) : is_digit(o) ? 3 : 0; }
/* q: predicted byte, 256 = none */
INL void contexts(const regs *r, uint32_t q, uint32_t bias, const uint8_t *base, uint32_t lo, uint32_t pos, uint32_t ctxs, uint32_t *h)
{
    const uint32_t c4 = r->c4, c8 = r->c8, c1 = c4 & 255, col = r->col < 255 ? r->col : 255;
    const uint32_t up = r->lprev - bias + r->col;
    const uint32_t ab = r->lprev && r->lstart - r->lprev > r->col && up >= lo && up < pos ? base[up] : 0;
    const uint32_t ab1 = ab && up + 1 < pos ? base[up + 1] : 0;
    const uint32_t o = r->fptr ? base[r->fptr - bias] : 256, o1 = r->fptr && r->fptr - bias + 1 < pos ? base[r->fptr - bias + 1] : 0;
    const uint32_t delta = o << 8 | o1, how = 1u << 31 | r->cmp << 8 | (r->num > 0);
    const int numeric = r->num || is_digit(o);
    int k = 0;
    UNROLL for (uint32_t i = 0; i < MAXC; i++) {
        uint32_t v = 0, u = 0;
        if (!(ctxs >> i & 1)) continue;
        switch (i) {
        case 0: v = c4 & 0xffff; break;
        case 1: v = c4 & 0xffffff; break;
        case 2: v = r->word; u = c1; break;
        case 3: if (numeric) { v = delta; u = how; } else { v = r->key; u = r->word * 3 + c1; } break;
        case 4: v = ab << 16 | col; break;
        case 5: v = ab << 8 | c1; u = ab1; break;
        case 6: v = c4; break;
        case 7: v = c4; u = c8 & 0xffff; break;
        case 8: v = r->word * 3 + r->word1; u = c1; break;
        case 9: v = r->punct; u = c1 | ab << 8; break;
        case 10: v = q << 8 | c1; u = r->miss; break;
        case 11: if (numeric) { v = delta; u = how; } else { v = r->punct; u = c1 | ab << 8; } break;
        case 12: v = r->first; u = r->word * 3 + c1; break;
        case 13: v = r->num; u = is_digit(c1) ? c1 : 0; break;
        case 14: break;                                  /* order 0 */
        case 15: v = c4 & 0xff00ff00; break;
        case 16: v = ab << 24 | (c4 & 0xffff); u = ab1; break;
        case 17: v = r->punct; u = r->word; break;
        case 18: v = delta; u = how; break;
        case 19: v = r->key; u = r->str; break;
        default: v = o << 16 | q; u = r->cmp; break;
        }
        h[k++] = mix32(v * 0x2C1B3C6Du + (u + i * 0x01000193u) * 0x297A2D39u);
    }
}

/* Rows of the hashed flag predictors for the predicted byte q; o: byte at the field pointer, 256 = none */
INL void flag_rows(const regs *r, uint32_t q, uint32_t o, uint32_t *row)
{
    const uint32_t v[NFX] = {r->c4 << 16, r->word, r->c4, r->punct, r->c4 << 8, o | (r->col < 255 ? r->col : 255) << 9 | r->cmp << 20};
    UNROLL for (int i = 0; i < NFX; i++) row[i] = (v[i] * 0x2C1B3C6Du + q * 0x297A2D39u) >> (32 - FXBITS);
}
INL uint32_t len_bucket(uint32_t n)      /* 0..31 */
{
    if (n < 16) return n;
    if (n < 32) return 16 + ((n - 16) >> 2);
    const uint32_t l = 31 - (uint32_t)__builtin_clz(n), b = 10 + 2 * l + (n >> (l - 1) & 1);
    return b > 31 ? 31 : b;
}
INL uint32_t col_bucket(uint32_t n)      /* 0..7 */
{
    if (n < 32) return n >> 3;
    const uint32_t b = 30 - (uint32_t)__builtin_clz(n);
    return b > 7 ? 7 : b;
}
INL uint32_t run_hash(const regs *r) { return mix32(r->word * 0x2C1B3C6Du + (r->c4 & 0xffff) * 0x297A2D39u); }
INL uint32_t apm_p(const uint16_t *a, int x, int *cell)
{
    const int v = x + LIM, i = v >> 7, f = v & 127;
    *cell = i + (f >> 6);
    return (uint32_t)(a[i] * (128 - f) + a[i + 1] * f) >> 7;
}

/* ---- one byte through the mixer ----
   The inputs of a bit are read before the update for the bit above it, so that the likely successor can be
   fetched while that bit is still being decoded. */
enum { MAXG = (MAXC + 7) / 8 };         /* groups of eight contexts */
typedef struct { vec8 e[2 * MAXG]; uint64_t s[MAXG]; } fetch;     /* e: four sm entries each; s: eight states each */
/* Bit j is set if the model's context number j has a fixed state map. */
INL uint32_t fixed_maps(uint32_t ctxs)
{
    uint32_t m = 0;
    int j = 0;
    UNROLL for (int i = 0; i < MAXC; i++) if (ctxs >> i & 1) m |= (FIXED >> i & 1) << j++;
    return m;
}
INL void gather(const aer_cm *z, uint64_t row[][16], uint32_t node, int nc, fetch *f)
{
    UNROLL for (int i = 0; i < nc; i += 4) {
        if (i % 8 == 0) f->s[i / 8] = row[i / 8][node];
        const uint64_t s = f->s[i / 8] >> 8 * (i % 8);
        f->e[i / 4] = v_quad(z->sm[i][s & 255], z->sm[i + 1][s >> 8 & 255], z->sm[i + 2][s >> 16 & 255], z->sm[i + 3][s >> 24 & 255]);
    }
}
/* y8 < 0 decodes. expb: predicted byte or -1. mrow: row of the match bit predictor and msel: weight row
   while the byte agrees with expb. */
INL uint32_t code_byte(aer_cm *z, regs *r, coder *cd, const uint8_t *base, uint32_t lo, uint32_t pos, int y8,
                       int expb, uint32_t mrow, uint32_t msel, uint32_t ctxs)
{
    const tables *t = &z->t;
    const int dec = y8 < 0, nc = __builtin_popcount(ctxs), nin = nc + 4;
    const uint32_t mask = (1u << (z->ht_bits - 6)) - 1, c1 = r->c4 & 255, fixed = fixed_maps(ctxs);
    uint8_t *const ht = z->ht, *sl[8 * MAXG];
    uint32_t h[MAXC], c0 = 1, seen = 0;
    uint8_t spare[16] = {0};             /* fills the last group */
    uint64_t row[MAXG][16];
    fetch f[2], *g = &f[0];
    const uint32_t fs = field_state(r, r->fptr ? base[r->fptr - z->bias] : 256);
    UNROLL for (int i = nc; i < 8 * MAXG; i++) sl[i] = spare;
    const uint32_t rh = run_hash(r), was = z->run[rh >> (32 - RUNBITS)];
    const uint32_t runs = (was >> 12 ^ rh) & 15 ? 0 : was >> 8 & 15, rbyte = was & 255;
    const uint32_t agree = expb < 0 ? 0 : rbyte == (uint32_t)expb ? 1 : 2, runrow = (agree * 16 + runs) * 8, set3 = runs ? 1 + agree : 0;
    const uint32_t k1 = t->cls[c1], k2 = t->cls[r->c4 >> 8 & 255], k3 = t->cls[r->c4 >> 16 & 255];
    const uint32_t ml4 = (r->mlen > 0) + (r->mlen > 11) + (r->mlen > 31);
    int16_t (*const set0)[MAXIN] = z->w1[0] + (size_t)(r->inq * 8 + k1) * 256;
    int16_t (*const set2)[MAXIN] = z->w1[2] + (size_t)((k3 - 2 < 4u) * 256 + k1 * 32 + k2 * 4 + ml4) * 8;
    contexts(r, expb < 0 ? 256 : (uint32_t)expb, z->bias, base, lo, pos, ctxs, h);
    UNROLL for (int i = 0; i < nc; i++) __builtin_prefetch(ht + (size_t)((h[i] >> 10) & mask) * 64);
    UNROLL for (int i = 0; i < nc; i++) { sl[i] = slot(ht, mask, h[i]); seen += sl[i][1] != 0; }
    UNROLL for (int i = 0; i < nc; i += 8) rows_in(sl + i, row[i / 8]);
    gather(z, row, 1, nc, g);
    UNROLL for (int b = 0; b < 8; b++) {
        if (b == 4) {
            int i = 0;
            UNROLL for (int k = 0; k < MAXC; k++) {
                if (!(ctxs >> k & 1)) continue;
                const uint32_t m = mix32(h[i] + c0 * 0x9E3779B1u);
                /* Contexts 4 and up have fewer successors: stay in the same 128 bytes, so one miss serves both.
                   The largest model is not built for speed. */
                const int own = k < 4 || nc == 20;
                h[i] = own ? m : ((h[i] ^ 1024) & ~1023u) | (m & 1023);
                if (own) __builtin_prefetch(ht + (size_t)((m >> 10) & mask) * 64);
                i++;
            }
            UNROLL for (i = 0; i < nc; i += 8) rows_out(sl + i, row[i / 8]);
            seen = 0;
            UNROLL for (i = 0; i < nc; i++) { sl[i] = slot(ht, mask, h[i]); seen += sl[i][1] != 0; }
            g = &f[0];
            UNROLL for (i = 0; i < nc; i += 8) rows_in(sl + i, row[i / 8]);
            gather(z, row, 1, nc, g);
        }
        const uint32_t node = b < 4 ? c0 : (c0 & ((1u << (b - 4)) - 1)) | 1u << (b - 4);
        uint32_t *ms = NULL;
        int eb = 0, m0 = 0, m1 = 0;
        if (expb >= 0 && (uint32_t)(expb | 256) >> (8 - b) == c0) {
            eb = expb >> (7 - b) & 1;
            ms = &z->msm[mrow * 8 + (uint32_t)b];
            const int s = stretch(t, *ms >> 16);
            m0 = eb ? s : -s;
        }
        uint32_t *rs = NULL;
        int rb = 0;
        if (runs && (rbyte | 256) >> (8 - b) == c0) {
            rb = rbyte >> (7 - b) & 1;
            rs = &z->runp[runrow + (uint32_t)b];
            const int s = stretch(t, *rs >> 16);
            m1 = rb ? s : -s;
        }
        uint16_t *o1 = &z->o1[c1 << 8 | c0];
        const uint64_t tail = lane(m0, 0) | lane(m1, 1) | lane(stretch(t, *o1), 2) | lane(256, 3);
        vec8 x[MAXIN / 8], wv[NSET][MAXIN / 8];
        UNROLL for (int i = 0; i < nin; i += 8)
            x[i / 8] = i + 8 <= nc ? v_odd(g->e[i / 4], g->e[i / 4 + 1]) : i < nc ? v_odd_join(g->e[i / 4], tail) : v_join(tail, 0);
        const size_t bz = (size_t)b;     /* size_t cannot wrap, so the bit becomes a constant offset */
        int16_t *const w[NSET] = {set0[c0], z->w1[1][(size_t)(ms ? msel : 0) * 8 + bz],
                                  set2[bz], z->w1[3][(size_t)((set3 * 4 + fs) * 21 + seen) * 8 + bz]};
        UNROLL for (int k = 0; k < NSET; k++) UNROLL for (int i = 0; i < nin; i += 8) wv[k][i / 8] = v_load(w[k] + i);
        const vec8 o = v_dot4(x, wv, nin), wo = v_load(z->w2[c0]);
        const uint64_t ob = v_low(o);
        const int sf = v_dot(o, wo);
        const uint32_t pf = squash(t, sf);
        uint16_t *a2 = z->apm[(ms ? (uint32_t)(expb + 1) << 8 & 0xff00 : 0) | c0];
        int i2;
        const uint32_t p2 = apm_p(a2, sf, &i2);
        const uint32_t p = (pf + p2 * 3 + 2) >> 2;  /* may be 0: the coder then keeps one value for y = 1 */

        /* Fetch the likely successor before the bit is known; a wrong guess only costs time. */
        const int more = b != 3 && b != 7;
        fetch *const next = &f[(b & 1) ^ 1];
        uint32_t y = dec ? 0 : (uint32_t)y8 >> (7 - b) & 1;
        if (dec && sf >= 0) {
            y = 1;
            __asm__ volatile("" : "+r"(y));              /* keep this a branch: the next bit then starts without waiting for sf */
        }
        if (b == 7) {                    /* match entries, flag rows and slots of the next byte, should this one end as expected; only a hint, so stale bytes at pos do no harm */
            regs n = *r;
            const uint32_t nq = r->mptr - z->bias + 1, qn = expb >= 0 && nq < pos ? base[nq] : 256;
            uint32_t hn[MAXC];
            push(z, &n, (c0 << 1 | y) & 255, pos + z->bias + 1, base, lo);
            __builtin_prefetch(&z->run[run_hash(&n) >> (32 - RUNBITS)], 1);
            contexts(&n, qn, z->bias, base, lo, pos, ctxs, hn);
            __builtin_prefetch(&z->ms[n.hs >> (32 - z->mm_bits)], 1);
            __builtin_prefetch(&z->ml[n.hl >> (32 - z->mm_bits)], 1);
            if (qn < 256) {
                uint32_t row7[NFX];
                flag_rows(&n, qn, n.fptr ? base[n.fptr - z->bias] : 256, row7);
                UNROLL for (int i = 0; i < NFX; i++) __builtin_prefetch(&z->fx[i][row7[i]], 1);
            }
            UNROLL for (int i = 0; i < nc; i++) __builtin_prefetch(ht + (size_t)((hn[i] >> 10) & mask) * 64);
        }
        if (more) gather(z, row, 2 * node + y, nc, next);
        if (dec) {
            if (__builtin_expect(dec_bit(cd, p) != y, 0)) {
                y ^= 1;
                __asm__ volatile("" : "+r"(y));          /* keep this a branch */
                if (more) gather(z, row, 2 * node + y, nc, next);
            }
        } else enc_bit(cd, y, p);

        const int t16 = (int)y << 16;
        const int learn = -((uint32_t)(t16 - (int)pf + 1024) > 2048);    /* nearly right: leave the weights alone */
        const vec8 err = v_errors(t16, squash(t, (int16_t)ob), squash(t, (int16_t)(ob >> 16)), squash(t, (int16_t)(ob >> 32)),
                                  squash(t, (int16_t)(ob >> 48)), RATE & learn);
        UNROLL for (int k = 0; k < NSET; k++) {
            const vec8 e = v_lane(err, k);
            UNROLL for (int i = 0; i < nin; i += 8) v_store(w[k] + i, v_train(wv[k][i / 8], x[i / 8], e));
        }
        v_store(z->w2[c0], v_train(wo, o, v_dup((((t16 - (int)pf) * 2) >> 5) & learn)));
        shift_up(&a2[i2], (int)y, 6);
        UNROLL for (int i = 0; i < nc; i += 8) {
            const vec8 p8 = v_shift7(v_even(g->e[i / 4], g->e[i + 8 <= nc ? i / 4 + 1 : i / 4]), -y & 65535);
            const uint64_t pv[2] = {v_low(p8), v_high(p8)};
            uint64_t to = 0;
            UNROLL for (int k = i; k < i + 8 && k < nc; k++) {
                const uint32_t s = g->s[i / 8] >> 8 * (k % 8) & 255;
                if (!(fixed >> k & 1)) z->sm[k][s] = pair(t, pv[(k - i) / 4] >> 16 * (k % 4) & 65535);
                to |= (uint64_t)t->nx[y][s] << 8 * (k % 8);
            }
            row[i / 8][node] = to;
        }
        shift_up(o1, (int)y, 6);
        if (ms) counter_up(t, ms, (int)y == eb);
        if (rs) counter_up(t, rs, (int)y == rb);
        if (more) g = next;
        c0 = c0 << 1 | y;
    }
    UNROLL for (int i = 0; i < nc; i += 8) rows_out(sl + i, row[i / 8]);
    z->run[rh >> (32 - RUNBITS)] = (uint16_t)((c0 & 255) | (runs && rbyte == (c0 & 255) ? runs + (runs < 15) : 1) << 8 | (rh & 15) << 12);
    return c0 & 255;
}

/* ---- blocks ---- */
INL void try_match(regs *r, uint32_t bias, const uint8_t *base, uint32_t lo, uint32_t pos, uint32_t cand, uint32_t minl)
{
    const uint32_t d = pos + bias - cand;
    if (!cand || d - 1 >= pos - lo || cand == r->mptr) return;
    const uint8_t *p = base + pos - 1, *q = p - d;
    const uint32_t room = pos - lo - d, maxl = room < 64 ? room : 64;
    uint32_t n = 0;
    while (n + 8 <= room && n < 64) {            /* eight bytes at a time while they are inside the window */
        const uint64_t x = lz_read64(p - n - 7) ^ lz_read64(q - n - 7);
        if (x) { n += (uint32_t)__builtin_clzll(x) >> 3; goto found; }
        n += 8;
    }
    while (n < maxl && p[-(ptrdiff_t)n] == q[-(ptrdiff_t)n]) n++;
found:
    if (n >= minl && n > r->mlen) { r->mptr = cand; r->mlen = n; r->miss = 0; }
}
/* After a miss that ended a match: the same place may have moved by an insertion or deletion. Look for the last four
   bytes at most NEAR places from where the broken match goes on; nearest first, the later one of equals. */
INL void realign(regs *r, uint32_t bias, const uint8_t *base, uint32_t lo, uint32_t pos)
{
    const uint32_t at = r->mptr - bias;
    if (at - lo < NEAR + 4 || at + NEAR >= pos) return;
    const uint8_t *const p = base + at - NEAR - 4, *const w = base + pos - 4;
    uint8_t eq[2 * NEAR + 8];
    uint64_t back = 0, on = 0;
    for (int i = 0; i < 2 * NEAR + 1; i++) eq[i] = (uint8_t)((p[i] == w[0]) & (p[i + 1] == w[1]) & (p[i + 2] == w[2]) & (p[i + 3] == w[3]));
    for (int i = 0; i < NEAR; i++) { back |= (uint64_t)eq[NEAR - 1 - i] << i; on |= (uint64_t)eq[NEAR + 1 + i] << i; }
    if (!(back | on)) return;
    const uint32_t d = (uint32_t)__builtin_ctzll(back | on);
    r->mptr += on >> d & 1 ? d + 1 : ~d;
    const uint8_t *const q = base + (r->mptr - bias);
    uint32_t n = 4;
    while (n < 32 && (size_t)(q - base) - n > lo && q[-(ptrdiff_t)n - 1] == base[pos - n - 1]) n++;
    r->mlen = r->mptr ? n : 0;           /* landed on "none": a length would keep the match search off */
    r->miss = 2;
}
/* Fetches what the match stage of the next byte needs if this one is q, as predicted, and the next prediction is qn. */
INL void prefetch_next(const aer_cm *z, const regs *r, uint32_t qn, uint32_t q)
{
    const unsigned msh = 32 - z->mm_bits;
    const uint32_t e = qn * 0x297A2D39u, c4 = r->c4 << 8 | q;
    __builtin_prefetch(&z->ms[roll(r->hs, 6, q) >> msh], 1);
    __builtin_prefetch(&z->ml[roll(r->hl, 2, q) >> msh], 1);
    __builtin_prefetch(&z->fx[0][((c4 << 16) * 0x2C1B3C6Du + e) >> (32 - FXBITS)], 1);
    __builtin_prefetch(&z->fx[2][(c4 * 0x2C1B3C6Du + e) >> (32 - FXBITS)], 1);
    __builtin_prefetch(&z->fx[4][((c4 << 8) * 0x2C1B3C6Du + e) >> (32 - FXBITS)], 1);
}
enum { ENC, DEC, PROBE };
INL void run(aer_cm *z, coder *cd, const uint8_t *base, uint8_t *out, uint32_t lo, uint32_t start, uint32_t end,
             int mode, uint32_t ctxs)
{
    const tables *t = &z->t;
    /* The first byte after a reset is 1 wherever the buffer holds it: both sides must wrap at the same byte. */
    if (z->fresh) { z->bias = 1 - start; z->fresh = 0; }
    const uint32_t bias = z->bias, thr = z->thr << 8;
    const unsigned msh = 32 - z->mm_bits;
    uint32_t nflag = 0, nfull = 0;
    regs r = z->r;
    coder k = *cd;
    if (r.mptr && r.mptr - bias - lo >= start - lo) r.mptr = r.mlen = 0;     /* left the window */
    if (r.fptr && r.fptr - bias - lo >= start - lo) r.fptr = 0;
    for (uint32_t pos = start; pos < end; pos++) {
        const uint32_t ap = pos + bias;
        const int y8 = mode == DEC ? -1 : base[pos];
        uint32_t *const ps = &z->ms[r.hs >> msh], *const pl = &z->ml[r.hl >> msh];
        const int deep = r.mlen >= DEEP;     /* one predictor is enough; all misses are forgiven by then */
        if (r.mlen < 16) try_match(&r, bias, base, lo, pos, *pl, 14);
        if (r.mlen < 16) try_match(&r, bias, base, lo, pos, *ps, 6);
        *ps = *pl = ap;
        if (r.brk) {
            r.brk--;
            if (r.mlen < 4 && r.mptr) realign(&r, bias, base, lo, pos);
        }
        int c = -1, sf = 0;
        const int q = r.mptr ? base[r.mptr - bias] : -1;
        const uint32_t lb = len_bucket(r.mlen), o = r.fptr ? base[r.fptr - bias] : 256;
        int16_t *const fw = z->fw[(col_bucket(r.col) * 32 + (q >= 0 ? t->word[q] : 0) * 16u + t->word[r.c4 & 255] * 8u + (o != 256 && (int)o != q) * 4u + field_state(&r, o)) * 32 + lb];
        uint32_t p = 0, mrow = 256 | r.miss << 5 | lb, msel = 1;
        uint16_t *fp[NFLAG] = {0};
        vec8 x = v_join(0, 0);
        if (deep) {
            uint32_t *f = &z->fd[(uint32_t)q << 8 | (r.c4 & 255)];
            uint32_t hit = (uint32_t)(y8 == q);
            p = *f >> 16;
            p += p < 65535;
            if (mode == DEC) hit = dec_bit(&k, p);
            else if (mode == ENC) enc_bit(&k, hit, p);
            counter_up(t, f, (int)hit);
            if (hit) { c = q; nflag++; }
        } else if (q >= 0) {
            uint32_t fr[NFX];
            flag_rows(&r, (uint32_t)q, o, fr);
            uint64_t xw[2] = {0, 0};
            fp[0] = &z->f0[r.miss << 5 | lb];
            fp[1] = &z->f1[lb << 8 | (uint32_t)q];
            UNROLL for (int i = 0; i < NFX; i++) fp[2 + i] = &z->fx[i][fr[i]];
            UNROLL for (int i = 0; i < NFLAG; i++) xw[i / 4] |= lane(stretch(t, *fp[i]), i % 4);
            x = v_join(xw[0], xw[1]);
            sf = v_dot(x, v_load(fw));
            p = squash(t, sf);
            if (mode == PROBE) {
                if (y8 == q) { z->hist[p >> 8]++; c = q; }
            } else if (p >= thr) {
                uint32_t hit = (uint32_t)(y8 == q);
                if (mode == DEC) hit = dec_bit(&k, p); else enc_bit(&k, hit, p);
                if (hit) { c = q; nflag++; }
            } else { mrow = (uint32_t)(sf + LIM) >> 5; msel = 2 + ((uint32_t)(sf + LIM) >> 7); }
        }
        if (c < 0) {
            nfull++;
            if (mode != PROBE && q >= 0) prefetch_next(z, &r, r.mptr - bias + 1 < pos ? base[r.mptr - bias + 1] : 0, (uint32_t)q);
            c = mode == PROBE ? y8 : (int)code_byte(z, &r, &k, base, lo, pos, y8, q, mrow, msel, ctxs);
            if (mode == DEC && msel == 1 && c == q) k.over += 5;     /* the flag ruled this byte out: never valid */
        }
        if (q >= 0) {
            const int hit = c == q;
            if (!deep) {
                UNROLL for (int i = 0; i < NFLAG; i++) shift_up(fp[i], hit, i < 2 ? 6 : 4);
                v_store(fw, v_train(v_load(fw), x, v_dup((((hit << 16) - (int)p) * 6) >> 5)));
            }
            r.mptr++;
            if (hit) {
                r.mlen += r.mlen < 65535;
                if (r.cool) r.cool--;
                else if (r.miss) { r.miss--; r.cool = 16; }
            } else { if (r.mlen >= 6) r.brk = 24; r.mlen = 0; r.cool = 16; r.miss += r.miss < 7; }
            if (!r.mptr) r.mlen = 0;     /* wrapped onto "none" after 4 GiB */
        }
        if (mode == DEC) out[pos] = (uint8_t)c;
        uint32_t *const e = push(z, &r, (uint32_t)c, ap + 1, base, lo);
        if (e) *e = ap + 1;
    }
    z->nflag += nflag; z->nfull += nfull;
    z->r = r;
    *cd = k;
}
static void run_model(aer_cm *z, coder *c, const uint8_t *base, uint8_t *out, uint32_t lo, uint32_t start, uint32_t end)
{
#define R(m) if (out) run(z, c, base, out, lo, start, end, DEC, CTX##m); else run(z, c, base, NULL, lo, start, end, ENC, CTX##m); break
    switch (z->cfg >> 4) {
    case 0: R(0);
    case 1: R(1);
    case 2: R(2);
    default: R(3);
    }
#undef R
}

size_t aer_cm_encode(aer_cm *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end, uint8_t *dst, size_t cap)
{
    if (cap < 3) return 0;
    coder c = {0, 0xffffffffu, 0, NULL, NULL, dst + 2, dst + cap, 0};
    dst[0] = (uint8_t)z->cfg;
    dst[1] = (uint8_t)z->thr;
    run_model(z, &c, base, NULL, lo, start, end);
    uint32_t v;
    const int k = coder_tail(&c, &v);
    for (int i = 0; i < k; i++) { if (c.out == c.out_end) return 0; *c.out++ = (uint8_t)(v >> (24 - 8 * i)); }
    return c.over ? 0 : (size_t)(c.out - dst);
}
aer_status aer_cm_decode(aer_cm *z, const uint8_t *src, size_t n, uint8_t *base, uint32_t lo, uint32_t start, uint32_t end)
{
    if (n < 2 || src[0] != z->cfg) return AER_E_CORRUPT;
    z->thr = src[1];
    coder c = {0, 0xffffffffu, 0, src + 2, src + n, NULL, NULL, 0};
    for (int i = 0; i < 4; i++) c.x = c.x << 8 | next_byte(&c);
    run_model(z, &c, base, base, lo, start, end);
    /* Exactly one payload is valid: all of it used, ending in the tail the encoder would write. */
    uint32_t v;
    const int k = coder_tail(&c, &v);
    return c.in == c.in_end && c.over == 4 - k && c.x == v ? AER_OK : AER_E_CORRUPT;
}

/* ---- planning ---- */
void aer_cm_probe(aer_cm *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end, aer_cm_tally *add)
{
    coder c = {0};
    z->nflag = z->nfull = 0;
    z->hist = add->hist;
    run(z, &c, base, NULL, lo, start, end, PROBE, 0);
    add->flagged += z->nflag;
    add->mixed += z->nfull;
}
int aer_cm_choose(const aer_cm_tally *y, uint64_t cycles, int fixed, unsigned *model, unsigned *thr)
{
    const unsigned top = fixed ? *model : 3, low = fixed ? *model : 0;
    static const uint8_t fl[4] = {0, 160, 228, 228};    /* a stronger model pays only if it can flag nearly as freely */
    uint64_t n = y->flagged + y->mixed;
    for (int i = 0; i < 256; i++) n += y->hist[i];
    for (unsigned m = top + 1; m-- > low;) {
        uint64_t mixed = y->mixed;                       /* right predictions below the threshold are mixed too */
        int best = -1;
        for (int i = 0; i <= 250; i++) {
            if (cost(m, n - mixed, mixed) <= cycles) best = i;
            mixed += y->hist[i];
        }
        if (best >= (m == low ? 0 : fl[m])) { *model = m; *thr = (unsigned)best; return 1; }   /* a weaker model beats a low threshold */
    }
    *model = low; *thr = 0;
    return 0;
}
void aer_cm_counts(const aer_cm *z, uint64_t *flagged, uint64_t *mixed) { *flagged = z->nflag; *mixed = z->nfull; }
uint64_t aer_cm_cycles(const aer_cm *z) { return cost(z->cfg >> 4, z->nflag, z->nfull); }
