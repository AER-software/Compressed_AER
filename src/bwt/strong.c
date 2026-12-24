#include "strong.h"
#include <stddef.h>
#include <string.h>
#if defined(__ARM_NEON) && !defined(AER_SCALAR)
#include <arm_neon.h>
#define STRONG_NEON 1
#endif

enum { NI = 8, KNOTS = 33, LIM = 2047, SLOTS = 16 };
typedef uint16_t prob;                      /* of a 1 bit, out of 65536 */
typedef struct {
    int16_t w[2][8192][NI];                 /* weights, 16384 = 1 */
    prob s0[256], s1[256], s2[256][256], s3[256][256], s4[1 << SLOTS][16], s5[8][8][256];
    prob r0[256][64], r1[8][8][64], r2[256][8][64], r3[65536][16], r4[8][8][8][64], r5[256][256][16];
    prob apm[2][512][KNOTS];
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
        for (int i = 0; i < 512; i++)
            if (k || i) memcpy(m->apm[k][i], m->apm[0][0], sizeof m->apm[0][0]);
}

typedef struct { uint32_t x1, x2, x; const uint8_t *in, *in_end; uint8_t *out, *out_end; int over; } coder;
static inline uint32_t next(coder *c) { if (c->in < c->in_end) return *c->in++; c->over++; return 0; }
static inline __attribute__((always_inline)) unsigned code(coder *c, const int enc, uint32_t p, unsigned y) {
    uint32_t mid = c->x1 + (uint32_t)(((uint64_t)(c->x2 - c->x1) * p) >> 16);
    if (!enc) y = c->x <= mid;
    /* no branches: the bits are close to random */
    uint32_t x1 = y ? c->x1 : mid + 1, x2 = y ? mid : c->x2;
    unsigned n = (unsigned)__builtin_clz((x1 ^ x2) | 1) & 24;   /* leading bits both ends agree on, whole bytes */
    if (enc) {
        for (unsigned k = 0; k < n; k += 8) { if (c->out == c->out_end) c->over = 1; else *c->out++ = (uint8_t)(x2 >> (24 - k)); }
    } else if (__builtin_expect(c->in_end - c->in >= 4, 1)) {
        uint32_t v;
        memcpy(&v, c->in, 4);
        c->x = (uint32_t)(((uint64_t)c->x << 32 | __builtin_bswap32(v)) >> (32 - n));
        c->in += n >> 3;
    } else for (unsigned k = 0; k < n; k += 8) c->x = c->x << 8 | next(c);
    c->x1 = x1 << n;
    c->x2 = x2 << n | ((1u << n) - 1);
    return y;
}

/* One decision: its probabilities, weight set and refined estimate, then the outcome. */
typedef struct {
    prob *q[6], *t;
    int16_t *w;
#ifdef STRONG_NEON
    int16x8_t s, w0;
    uint16x8_t v;
#else
    int16_t s[NI];
#endif
    uint32_t p, o;
    unsigned y;
} step;
static inline __attribute__((always_inline)) void predict(model *m, step *a, const int kind, unsigned ws, unsigned ac) {
    a->w = m->w[kind][ws];
    int32_t dot = 0;
#ifdef STRONG_NEON
    /* lane by lane: a vector load after six small stores would wait for all of them */
    const int16_t *st = m->st;
    int16x8_t vs = vdupq_n_s16(0), vw = vld1q_s16(a->w);
    uint16x8_t v = vreinterpretq_u16_s16(vs);
#define TAKE(i) { uint32_t u = *a->q[i]; v = vsetq_lane_u16((uint16_t)u, v, i); vs = vld1q_lane_s16(st + (u >> 4), vs, i); }
    TAKE(0) TAKE(1) TAKE(2) TAKE(3) TAKE(4) TAKE(5)
#undef TAKE
    a->v = v;
    a->w0 = vw;
    a->s = vs;
    dot = vaddvq_s32(vmlal_high_s16(vmull_s16(vget_low_s16(vs), vget_low_s16(vw)), vs, vw));
#else
    for (int i = 0; i < NI; i++) {
        a->s[i] = i < 6 ? m->st[*a->q[i] >> 4] : 0;
        dot += a->s[i] * a->w[i];
    }
#endif
    int x = dot >> 14;
    x = x < -LIM ? -LIM : x > LIM ? LIM : x;
    uint32_t at = (uint32_t)(x + 2048), j = at >> 7, f = at & 127;
    prob *t = m->apm[kind][ac] + j;
    a->p = m->sq[at];
    uint32_t r = (t[0] * (128 - f) + t[1] * f) >> 7, o = (a->p + r) >> 1;
    a->o = o < 16 ? 16 : o > 65520 ? 65520 : o;
    a->t = t + (f > 63);
}
/* Reads everything again, so that lanes that share a counter or a weight all count. */
static inline __attribute__((always_inline)) void learn(step *a, const int kind) {
    int32_t goal = a->y ? 65535 : 0, err = (goal - (int32_t)a->p) >> 1;     /* below 2^15 in size */
    *a->t = (prob)(*a->t + ((goal - *a->t) >> 6));
#ifdef STRONG_NEON
    vst1q_s16(a->w, vqaddq_s16(a->w0, vqrdmulhq_n_s16(a->s, (int16_t)err)));
    /* v + ((goal - v) >> r), floor: halving difference first keeps it inside 16 bits */
    static const int16_t shift[2][8] = {{-3, -6, -4, -4, -3, -4}, {-5, -4, -4, -4, -4, -5}};    /* 1 - rate */
    uint16x8_t v = a->v;
    int16x8_t d = vreinterpretq_s16_u16(vhsubq_u16(vdupq_n_u16((uint16_t)goal), v));
    v = vaddq_u16(v, vreinterpretq_u16_s16(vshlq_s16(d, vld1q_s16(shift[kind]))));
    vst1q_lane_u16(a->q[0], v, 0);
    vst1q_lane_u16(a->q[1], v, 1);
    vst1q_lane_u16(a->q[2], v, 2);
    vst1q_lane_u16(a->q[3], v, 3);
    vst1q_lane_u16(a->q[4], v, 4);
    vst1q_lane_u16(a->q[5], v, 5);
#else
    static const uint8_t rates[2][6] = {{4, 7, 5, 5, 4, 5}, {6, 5, 5, 5, 5, 6}};
    for (int i = 0; i < NI; i++) {
        int32_t v = a->w[i] + ((a->s[i] * err * 2 + 32768) >> 16);
        a->w[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    for (int i = 0; i < 6; i++) *a->q[i] = (prob)(*a->q[i] + ((goal - *a->q[i]) >> rates[kind][i]));
#endif
}

static inline unsigned level(uint32_t n) { return n < 2 ? 0 : n < 3 ? 1 : n < 5 ? 2 : n < 9 ? 3 : n < 17 ? 4 : n < 65 ? 5 : n < 1025 ? 6 : 7; }
/* Row of the shared table for the last two bytes and the start of a byte; rows may collide. */
static inline uint32_t slot(uint32_t two, uint32_t node) { return ((two << 5 | node) * 0x9E3779B1u) >> (32 - SLOTS); }
typedef struct { unsigned p1, p2, p3, l1, l2, v, same; uint8_t h[256], hh[256]; } past;
/* Bit b of a byte whose first b bits are node, a leading 1 included. two: rows for its two halves. */
static inline __attribute__((always_inline)) void byte_step(model *m, const past *a, step *s, unsigned b, unsigned d) {
    s->q[0] = &m->s0[d];
    s->q[1] = &m->s1[d];
    s->q[2] = &m->s2[a->p1][d];
    s->q[3] = &m->s3[a->p2][d];
    s->q[4] = b < 4 ? &m->s4[slot(a->p1 << 8 | a->p2, 1)][d] : &m->s4[slot(a->p1 << 8 | a->p2, d >> (b - 4))][(d & ((1u << (b - 4)) - 1)) | 1u << (b - 4)];
    s->q[5] = &m->s5[a->l1][a->l2][d];
    predict(m, s, 0, a->l1 * 8 + (a->p1 == a->p3) * 64u + b, d);
}
static inline __attribute__((always_inline)) void length_step(model *m, const past *a, step *s, unsigned at) {
    unsigned v = a->v, h = a->h[v], few = at < 16 ? at : 15;
    s->q[0] = &m->r0[v][at];
    s->q[1] = &m->r1[a->l1][a->same][at];
    s->q[2] = &m->r2[v][h][at];
    s->q[3] = &m->r3[v << 8 | a->p1][few];
    s->q[4] = &m->r4[h][a->hh[v]][a->l1][at];
    s->q[5] = &m->r5[a->p2][v][few];
    predict(m, s, 1, 1024 + h * 64u + at, h * 64u + at);
}
/* One walk for both directions. Returns 0 if the decoded runs do not fill l exactly.
   The estimates for the next decision are made before the current one is known, for both of its outcomes: they use
   other counters, weights and map entries than the current one, so the result is that of one decision after the other,
   but the processor need not wait. */
static inline __attribute__((always_inline)) int walk(model *m, coder *c, const int enc, uint8_t *l, uint32_t n) {
    past a = {0};
    step s[2][2];
    for (uint32_t i = 0; i < n;) {
        unsigned v = enc ? l[i] : 0, d = 1, lb = 0, u;
        uint32_t run = 1, got = 1;
        if (enc) { while (i + run < n && l[i + run] == v) run++; lb = 31u - (unsigned)__builtin_clz(run); }
        step *now = &s[1][0];
        byte_step(m, &a, now, 0, 1);
#define BYTE(b) { \
            step *then = s[b & 1]; \
            unsigned y = v >> (7 - b) & 1; \
            if (b < 7 && (!enc || !y)) byte_step(m, &a, &then[0], b + 1, d * 2); \
            if (b < 7 && (!enc || y)) byte_step(m, &a, &then[1], b + 1, d * 2 + 1); \
            now->y = y = code(c, enc, now->o, y); \
            learn(now, 0); \
            d = d * 2 + y; \
            now = &then[y]; }
        BYTE(0) BYTE(1) BYTE(2) BYTE(3) BYTE(4) BYTE(5) BYTE(6) BYTE(7)
#undef BYTE
        a.v = v = d & 255;
        a.same = (a.p2 == v) * 4u + (a.p3 == v);
        __builtin_prefetch(m->s4[slot(v << 8 | a.p1, 1)], 1);
        now = s[0];
        length_step(m, &a, now, 0);
        for (u = 0; u < 24; u++) {
            step *then = s[~u & 1];
            if (u < 14) length_step(m, &a, then, u + 1);        /* from 15 on they share counters */
            now->y = code(c, enc, now->o, u < lb);
            learn(now, 1);
            if (!now->y) break;
            if (u >= 14) length_step(m, &a, then, u + 1);
            now = then;
        }
        if (u > 23) return 0;
        for (unsigned b = u; b-- > 0;) {
            unsigned y = enc ? run >> b & 1 : 0;
            if (b + 2 >= u) {
                length_step(m, &a, now, 24 + (u > 7 ? 7 : u) * 4 + (b + 1 == u ? 0 : 1 + (got & 1)));
                y = now->y = code(c, enc, now->o, y);
                learn(now, 1);
            } else y = code(c, enc, 32768, y);
            got = got << 1 | y;
        }
        if (!enc) {
            if (got > n - i) return 0;
            if (got == 1) l[i] = (uint8_t)v;
            else memset(l + i, (int)v, got);
        }
        i += got;
        a.hh[v] = a.h[v];
        a.l2 = a.l1;
        a.l1 = a.h[v] = (uint8_t)level(got);
        a.p3 = a.p2;
        a.p2 = a.p1;
        a.p1 = v;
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
