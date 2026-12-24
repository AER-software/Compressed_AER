#include "strong.h"
#include <stddef.h>
#include <string.h>
#if defined(__ARM_NEON) && !defined(AER_SCALAR)
#include <arm_neon.h>
#define STRONG_NEON 1
#endif

enum { NI = 8, KNOTS = 33, LIM = 2047 };
typedef uint16_t prob;                      /* of a 1 bit, out of 65536 */
typedef struct {
    int16_t w[2][8192][NI];                 /* weights, 16384 = 1 */
    prob s0[256], s1[256], s2[256][256], s3[256][256], s4[65536][256], s5[8][8][256];
    prob r0[256][64], r1[8][8][64], r2[256][8][64], r3[65536][64], r4[8][8][8][64], r5[256][256][16];
    prob apm[2][65536][KNOTS];
    int16_t st[4096];                       /* stretch: ln(p / (1 - p)) in 1/256 */
    uint16_t sq[4096];                      /* squash, its inverse */
} model;
size_t bwt_strong_memory(void) { return sizeof(model); }

/* exp(-i / 256) in 2^-30, by repeated multiplication, so that no platform's libm matters. */
static void tables(model *m) {
    uint64_t e = UINT64_C(1) << 30, v[2049];
    for (int i = 0; i <= 2048; i++) { v[i] = e; e = (e * UINT64_C(1069555701) + (UINT64_C(1) << 29)) >> 30; }
    for (int i = 0; i < 4096; i++) {        /* 1 / (1 + exp(-x)), x = (i - 2048) / 256 */
        int x = i - 2048;
        uint64_t d = v[x < 0 ? -x : x], one = UINT64_C(1) << 30, q = x < 0 ? (d << 16) / (one + d) : (one << 16) / (one + d);
        m->sq[i] = (uint16_t)(q > 65535 - 32 ? 65535 - 32 : q < 32 ? 32 : q);
    }
    int x = 0;
    for (int i = 0; i < 4096; i++) {
        while (x < 4095 && m->sq[x] < i * 16 + 8) x++;
        m->st[i] = (int16_t)(x - 2048);
    }
}
static void fill16(uint16_t *p, size_t n, uint16_t v) { for (size_t i = 0; i < n; i++) p[i] = v; }
static void init(model *m) {
    tables(m);
    for (size_t i = 0; i < sizeof m->w / sizeof(int16_t); i++) ((int16_t *)m->w)[i] = i % NI < 6 ? 4915 : 0;
    size_t from = offsetof(model, s0);
    fill16((uint16_t *)(void *)((uint8_t *)m + from), (offsetof(model, apm) - from) / 2, 32768);
    for (int j = 0; j < KNOTS; j++) m->apm[0][0][j] = m->sq[j * 128 > 4095 ? 4095 : j * 128];
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < 65536; i++)
            if (k || i) memcpy(m->apm[k][i], m->apm[0][0], sizeof m->apm[0][0]);
}

typedef struct { uint32_t x1, x2, x; const uint8_t *in, *in_end; uint8_t *out, *out_end; int over; } coder;
static inline uint32_t next(coder *c) { if (c->in < c->in_end) return *c->in++; c->over++; return 0; }
static inline __attribute__((always_inline)) unsigned code(coder *c, const int enc, uint32_t p, unsigned y) {
    uint32_t mid = c->x1 + (uint32_t)(((uint64_t)(c->x2 - c->x1) * p) >> 16);
    if (!enc) y = c->x <= mid;
    if (y) c->x2 = mid; else c->x1 = mid + 1;
    while (!((c->x1 ^ c->x2) >> 24)) {
        if (enc) { if (c->out == c->out_end) c->over = 1; else *c->out++ = (uint8_t)(c->x2 >> 24); }
        else c->x = c->x << 8 | next(c);
        c->x1 <<= 8;
        c->x2 = c->x2 << 8 | 255;
    }
    return y;
}

/* Codes one bit with the probabilities q[0..5], which adapt at the rates of their kind. */
static const uint8_t rates[2][6] = {{4, 7, 5, 5, 4, 5}, {6, 5, 5, 5, 5, 6}};
static inline __attribute__((always_inline)) unsigned bit(model *m, coder *c, const int enc, const int kind, prob *const *q, unsigned ws, unsigned ac, unsigned y) {
    int16_t *w = m->w[kind][ws];
    int32_t dot = 0;
#ifdef STRONG_NEON
    /* lane by lane: a vector load after six small stores would wait for all of them */
    const int16_t *st = m->st;
    uint32_t v0 = *q[0], v1 = *q[1], v2 = *q[2], v3 = *q[3], v4 = *q[4], v5 = *q[5];
    int16x8_t vs = vdupq_n_s16(0), vw = vld1q_s16(w);
    vs = vld1q_lane_s16(st + (v0 >> 4), vs, 0);
    vs = vld1q_lane_s16(st + (v1 >> 4), vs, 1);
    vs = vld1q_lane_s16(st + (v2 >> 4), vs, 2);
    vs = vld1q_lane_s16(st + (v3 >> 4), vs, 3);
    vs = vld1q_lane_s16(st + (v4 >> 4), vs, 4);
    vs = vld1q_lane_s16(st + (v5 >> 4), vs, 5);
    dot = vaddvq_s32(vmlal_high_s16(vmull_s16(vget_low_s16(vs), vget_low_s16(vw)), vs, vw));
#else
    int16_t s[NI] = {0};
    for (int i = 0; i < 6; i++) s[i] = m->st[*q[i] >> 4];
    for (int i = 0; i < NI; i++) dot += s[i] * w[i];
#endif
    int x = dot >> 14;
    x = x < -LIM ? -LIM : x > LIM ? LIM : x;
    uint32_t p = m->sq[x + 2048], at = (uint32_t)(x + 2048), j = at >> 7, f = at & 127;
    prob *t = m->apm[kind][ac];
    uint32_t r = (t[j] * (128 - f) + t[j + 1] * f) >> 7, o = (p + r) >> 1;
    o = o < 16 ? 16 : o > 65520 ? 65520 : o;
    y = code(c, enc, o, y);
    int32_t goal = y ? 65535 : 0;
    t += j + (f > 63);
    *t = (prob)(*t + ((goal - *t) >> 6));
    int32_t err = (goal - (int32_t)p) >> 1;     /* below 2^15 in size */
#ifdef STRONG_NEON
    vst1q_s16(w, vqaddq_s16(vw, vqrdmulhq_n_s16(vs, (int16_t)err)));
#else
    for (int i = 0; i < NI; i++) {
        int32_t v = w[i] + ((s[i] * err * 2 + 32768) >> 16);
        w[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
#endif
    for (int i = 0; i < 6; i++) *q[i] = (prob)(*q[i] + ((goal - *q[i]) >> rates[kind][i]));
    return y;
}

static inline unsigned level(uint32_t n) { return n < 2 ? 0 : n < 3 ? 1 : n < 5 ? 2 : n < 9 ? 3 : n < 17 ? 4 : n < 65 ? 5 : n < 1025 ? 6 : 7; }
/* One walk for both directions. Returns 0 if the decoded runs do not fill l exactly. */
static inline __attribute__((always_inline)) int walk(model *m, coder *c, const int enc, uint8_t *l, uint32_t n) {
    unsigned p1 = 0, p2 = 0, p3 = 0, l1 = 0, l2 = 0;
    uint8_t h[256] = {0}, hh[256] = {0};
    for (uint32_t i = 0; i < n;) {
        unsigned v = enc ? l[i] : 0, node = 1, pq = p1 << 8 | p2;
        for (int k = 0; k < 512; k += 128) __builtin_prefetch((uint8_t *)m->s4[pq] + k, 1);
        uint32_t run = 0;
        if (enc) for (run = 1; i + run < n && l[i + run] == v; run++) {}
        for (int b = 7; b >= 0; b--) {
            prob *q[6] = {&m->s0[node], &m->s1[node], &m->s2[p1][node], &m->s3[p2][node], &m->s4[pq][node], &m->s5[l1][l2][node]};
            node = node * 2 + bit(m, c, enc, 0, q, l1 * 8 + (p1 == p3) * 64u + (7u - (unsigned)b), node | p1 << 8, v >> b & 1);
        }
        v = node & 255;
        __builtin_prefetch(m->r3[v << 8 | p1], 1);
        unsigned same = (p2 == v) * 4u + (p3 == v), lb = enc ? 31u - (unsigned)__builtin_clz(run) : 0, at, u;
#define LEN(y) ({ prob *q[6] = {&m->r0[v][at], &m->r1[l1][same][at], &m->r2[v][h[v]][at], &m->r3[v << 8 | p1][at], &m->r4[h[v]][hh[v]][l1][at], \
            &m->r5[p2][v][at < 16 ? at : 15]}; bit(m, c, enc, 1, q, 1024 + h[v] * 64u + at, h[v] * 64u + at, y); })
        for (u = 0; u < 24; u++) { at = u; if (!LEN(u < lb)) break; }
        if (u > 23) return 0;
        lb = u;
        uint32_t got = 1;
        for (unsigned b = lb; b-- > 0;) {
            unsigned y = enc ? run >> b & 1 : 0;
            if (b + 2 >= lb) { at = 24 + (lb > 7 ? 7 : lb) * 4 + (b + 1 == lb ? 0 : 1 + (got & 1)); y = LEN(y); }
            else y = code(c, enc, 32768, y);
            got = got << 1 | y;
        }
#undef LEN
        if (!enc) {
            if (got > n - i) return 0;
            memset(l + i, (int)v, got);
        }
        i += got;
        hh[v] = h[v];
        h[v] = (uint8_t)level(got);
        l2 = l1;
        l1 = h[v];
        p3 = p2;
        p2 = p1;
        p1 = v;
    }
    return 1;
}
size_t bwt_strong_encode(void *vm, const uint8_t *l, uint32_t n, uint8_t *out, size_t cap) {
    init(vm);
    coder c = {.x2 = UINT32_MAX, .out = out, .out_end = out + cap};
    walk(vm, &c, 1, (uint8_t *)(uintptr_t)l, n);
    for (int i = 0; i < 4; i++) { if (c.out == c.out_end) c.over = 1; else *c.out++ = (uint8_t)(c.x1 >> 24); c.x1 <<= 8; }
    return c.over ? 0 : (size_t)(c.out - out);
}
int bwt_strong_decode(void *vm, const uint8_t *in, size_t z, uint8_t *l, uint32_t n) {
    init(vm);
    coder c = {.x2 = UINT32_MAX, .in = in, .in_end = in + z};
    for (int i = 0; i < 4; i++) c.x = c.x << 8 | next(&c);
    return walk(vm, &c, 0, l, n) && c.in == c.in_end && !c.over;
}
