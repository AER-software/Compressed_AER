/* Context-mixing codec: long matches are coded with one flag per byte, everything else bit by bit
   with hashed bit histories, a two-layer logistic mixer and two adaptive probability maps.
   Integer only. Prototype: tunables are globals when AER_CM_TUNE is defined. */
#include "entropy/cm.h"
#include <stdlib.h>
#include <string.h>
#if defined(__ARM_NEON) && !defined(AER_CM_SCALAR)
#include <arm_neon.h>
#define CM_NEON 1
#endif

#ifdef AER_CM_TUNE
#include <stdio.h>
#endif
#include "entropy/cm_tune.h"

#define MAXC 24                          /* hashed contexts */
#define MAXIN 32                         /* mixer inputs, multiple of 4 */
#define NSET 4                           /* first-layer weight sets */
#define INL static inline __attribute__((always_inline))
#ifndef NOACCT
#define NOACCT 0
#endif
#define PREFETCH(p) __builtin_prefetch(p)

typedef struct { uint32_t x1, x2, x; const uint8_t *in, *in_end; uint8_t *out, *out_end; int full; } coder;

/* Everything derived from history. Kept in a local copy while a block runs. */
typedef struct {
    uint32_t c4, c8;                     /* last eight bytes */
    uint32_t hs, hl;                     /* rolling hashes of the last 6 and 16 bytes */
    uint32_t word, word1, word2;         /* hash of the current word and the two before it */
    uint32_t punct;                      /* hash of the non-word bytes of this line */
    uint32_t col, lstart, lprev;         /* column, absolute starts of this and the previous line */
    uint32_t indent, first, abv;         /* leading blanks, first four bytes, byte above */
    uint32_t mptr, mlen, miss, cool;     /* match: next position, length, recent misses, hits until one is forgiven */
    uint32_t ncoded;
} regs;

struct aer_cm {
    aer_allocator a;
    void *raw;
    unsigned cfg, ht_bits, mm_bits, thr; /* thr: flag bytes whose hit probability is >= thr / 256 */
    uint64_t hist[256];                  /* probe: correct predictions by probability / 256 */
    uint64_t nflag, nfull;               /* bytes flagged and bytes mixed since the last reset */
    uint8_t *ht;                         /* 2^ht_bits bytes, 64-byte lines of four 16-byte slots */
    uint32_t *mm;                        /* match table: hash -> position */
    uint32_t *mm2;
    uint32_t bias;                       /* absolute position = buffer position + bias */
    regs r;
    /* adaptive parts */
    uint16_t sm[MAXC][256];              /* state -> probability */
    int16_t w1[NSET][2048][MAXIN];
    int16_t w2[256][8];
    uint16_t apm1[65536][45];
    uint16_t apm2[65536][45];
    uint32_t fd[65536];                     /* flag predictor deep inside a match */
    uint32_t msm[4096];                  /* match bit predictor */
    uint16_t o0[256 * 256];              /* direct order-1 */
    uint16_t f1[4096], f3[16384], fx[5][1 << FTB];   /* flag predictors */
    int16_t fw[64][8];
    double bits[4];
};

/* ---- fixed tables ---- */
static uint16_t sq_t[5632];              /* squash(x) for x = i-2816, 16-bit probability */
static int16_t st_t[4096];               /* stretch(p) for p = 16i+8 */
static uint8_t nx_t[256][2], word_t[256];
static uint16_t sp_t[256];               /* initial probability per state */
static uint32_t rec_t[1024];
static int nstates;
static int tables_ready;

static int bound_t[8];
static void make_states(void)
{
    typedef struct { int n0, n1, h; } st;
    static st s[1024];
    bound_t[0] = B0; bound_t[1] = B1; bound_t[2] = B2; bound_t[3] = B3; bound_t[4] = B4; bound_t[5] = B5;
    bound_t[6] = 0; bound_t[7] = 0;
    int n = 1;
    s[0] = (st){0, 0, 1};
    for (int i = 0; i < n; i++)
        for (int y = 0; y < 2; y++) {
            int c[2] = {s[i].n0, s[i].n1};
            int tot = c[0] + c[1];
            c[y]++;
            int o = c[1 - y];
            if (o > 2) { int l = 0; while (o >> (l + 1)) l++; o = l + 1 + (o > DISC); }
            int lo = c[y] < o ? c[y] : o, hi = bound_t[lo > 5 ? 5 : lo];
            if (c[y] > hi) c[y] = hi;
            if (o > hi) o = hi;
            c[1 - y] = o;
            int h = tot + 1 <= HBITS && c[0] + c[1] == tot + 1 ? s[i].h * 2 + y : (c[0] && c[1] ? y : 0);
            int j = 0;
            while (j < n && !(s[j].n0 == c[0] && s[j].n1 == c[1] && s[j].h == h)) j++;
            if (j == n) { if (n < 1023) n++; s[j] = (st){c[0], c[1], h}; }
            if (i < 256) nx_t[i][y] = (uint8_t)j;
        }
    nstates = n;
    for (int i = 0; i < 256 && i < n; i++)
        sp_t[i] = (uint16_t)(((s[i].n1 * 2 + 1) * 65536u) / (unsigned)(2 * (s[i].n0 + s[i].n1) + 2));
}

INL int is_word(uint32_t c) { return (c - '0' < 10u) || ((c | 32) - 'a' < 26u) || c == '_' || c >= 128; }
static void make_tables(void)
{
    if (tables_ready) return;
    uint64_t e = 1u << 30;               /* e^(-i/256) in Q30 */
    for (int i = 0; i <= 2816; i++) {
        uint32_t p = (uint32_t)((e * 65536 + ((1u << 30) + e) / 2) / ((1u << 30) + e));
        if (p < 1) p = 1;
        sq_t[2816 - i] = (uint16_t)p;
        if (i < 2816) sq_t[2816 + i] = (uint16_t)(65536 - p);
        e = (e * 4278222862u + (1u << 31)) >> 32;    /* round(2^32 e^(-1/256)) */
    }
    int x = 0;
    for (int i = 0; i < 4096; i++) {
        while (x < 5631 && sq_t[x] < 16 * i + 8) x++;
        st_t[i] = (int16_t)(x - 2816);
    }
    for (int i = 0; i < 1024; i++) rec_t[i] = (uint32_t)(65536 * 2 / (2 * i + 3));
    for (uint32_t c = 0; c < 256; c++) word_t[c] = (uint8_t)is_word(c);
    make_states();
    tables_ready = 1;
}
INL uint32_t squash(int x)
{
    if (x > 2815) x = 2815;
    if (x < -2816) x = -2816;
    return sq_t[x + 2816];
}
INL int stretch(uint32_t p16) { return st_t[p16 >> 4]; }

/* 22-bit probability, 10-bit count. */
INL void sm_up(uint32_t *s, int y, uint32_t limit)
{
    uint32_t v = *s, n = v & 1023;
    int32_t p = (int32_t)(v >> 10);
    p += (int32_t)(((int64_t)((y << 22) - p) * rec_t[n]) >> 16);     /* stays in [0, 2^22) */
    *s = (uint32_t)p << 10 | (n < limit ? n + 1 : n);
}
INL uint32_t sm_p(uint32_t v) { return v >> 16; }


/* ---- arithmetic coder ---- */
INL void enc_bit(coder *c, int y, uint32_t p)
{
    uint32_t mid = c->x1 + (uint32_t)(((uint64_t)(c->x2 - c->x1) * p) >> 16);
    if (y) c->x2 = mid; else c->x1 = mid + 1;
    while (((c->x1 ^ c->x2) >> 24) == 0) {
        if (c->out == c->out_end) c->full = 1; else *c->out++ = (uint8_t)(c->x2 >> 24);
        c->x1 <<= 8; c->x2 = c->x2 << 8 | 255;
    }
}
INL int dec_bit(coder *c, uint32_t p)
{
    uint32_t mid = c->x1 + (uint32_t)(((uint64_t)(c->x2 - c->x1) * p) >> 16);
    int y = c->x <= mid;
    if (y) c->x2 = mid; else c->x1 = mid + 1;
    while (((c->x1 ^ c->x2) >> 24) == 0) {
        c->x1 <<= 8; c->x2 = c->x2 << 8 | 255;
        c->x = c->x << 8 | (c->in < c->in_end ? *c->in++ : 0);
    }
    return y;
}
#ifdef AER_CM_TUNE
#include <math.h>
#define ACCT(k, y, p) if (!dec && !NOACCT) (z->bits[k] -= log2(((y) ? (double)(p) : 65536.0 - (p)) / 65536.0))
#else
#define ACCT(k, y, p) ((void)0)
#endif

/* ---- mixer kernels: inputs Q8 in [-2816, 2815], weights int16 in Q14 ---- */
#define WQ 14
/* Inputs travel in registers: assembling them from narrow stores would defeat store forwarding. */
#ifdef CM_NEON
typedef int16x8_t vec8;
INL vec8 v_load(const int16_t *p) { return vld1q_s16(p); }
INL vec8 v_join(uint64_t lo, uint64_t hi) { return vcombine_s16(vcreate_s16(lo), vcreate_s16(hi)); }
#else
typedef struct { int16_t e[8]; } vec8;
INL vec8 v_load(const int16_t *p) { vec8 v; memcpy(&v, p, 16); return v; }
INL vec8 v_join(uint64_t lo, uint64_t hi)
{
    vec8 v;
    for (int i = 0; i < 4; i++) { v.e[i] = (int16_t)(lo >> 16 * i); v.e[i + 4] = (int16_t)(hi >> 16 * i); }
    return v;
}
#endif
INL int clampx(int64_t s) { return s > 2815 ? 2815 : s < -2816 ? -2816 : (int)s; }
INL int dot(const vec8 *x, const int16_t *w, int n)        /* n a multiple of 8, at most 64 */
{
#ifdef CM_NEON
    int32x4_t a = vdupq_n_s32(0), b = a;
#pragma clang loop unroll(full)
    for (int i = 0; i < n; i += 8) {
        int16x8_t xv = x[i / 8], wv = vld1q_s16(w + i);
        a = vmlal_s16(a, vget_low_s16(xv), vget_low_s16(wv));
        b = vmlal_high_s16(b, xv, wv);
    }
    int64_t s = vaddvq_s64(vpadalq_s32(vpaddlq_s32(a), b));
#else
    int64_t s = 0;
    for (int i = 0; i < n; i++) s += x[i / 8].e[i % 8] * w[i];
#endif
    return clampx(s >> WQ);
}
/* Four rows at once. The inputs of a model satisfy sum |x| < 2^16, so 32-bit sums cannot overflow. */
INL vec8 dot4(const vec8 *x, int16_t *const *w, int n, int16_t *o)      /* also returns o */
{
#ifdef CM_NEON
    int32x4_t a[4];
    for (int k = 0; k < 4; k++) a[k] = vdupq_n_s32(0);
#pragma clang loop unroll(full)
    for (int i = 0; i < n; i += 8) {
        int16x8_t xv = x[i / 8];
#pragma clang loop unroll(full)
        for (int k = 0; k < 4; k++) {
            int16x8_t wv = vld1q_s16(w[k] + i);
            a[k] = vmlal_high_s16(vmlal_s16(a[k], vget_low_s16(xv), vget_low_s16(wv)), xv, wv);
        }
    }
    int32x4_t s = vpaddq_s32(vpaddq_s32(a[0], a[1]), vpaddq_s32(a[2], a[3]));
    int16x4_t t = vmin_s16(vmax_s16(vqmovn_s32(vshrq_n_s32(s, WQ)), vdup_n_s16(-2816)), vdup_n_s16(2815));
    vst1_s16(o, t);
    return vcombine_s16(t, vdup_n_s16(0));
#else
    for (int k = 0; k < 4; k++) o[k] = (int16_t)dot(x, w[k], n);
    return v_load(o);
#endif
}
/* w += round(x * e / 2^15), saturating; |e| < 2^15 */
INL void train(const vec8 *x, int16_t *w, int n, int e)
{
#ifdef CM_NEON
    int16x8_t ev = vdupq_n_s16((int16_t)e);
#pragma clang loop unroll(full)
    for (int i = 0; i < n; i += 8)
        vst1q_s16(w + i, vqaddq_s16(vld1q_s16(w + i), vqrdmulhq_s16(x[i / 8], ev)));
#else
    for (int i = 0; i < n; i++) {
        int v = w[i] + ((x[i / 8].e[i % 8] * e + (1 << 14)) >> 15);
        w[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
#endif
}

/* ---- memory ---- */
size_t aer_cm_memory(unsigned cfg)
{
    if (cfg >> 6) return 0;
    unsigned hb = 16 + (cfg & 15);
    if (hb > 27) return 0;
    return sizeof(struct aer_cm) + ((size_t)1 << hb) + ((size_t)8 << (hb > 24 ? 22 : hb - 2)) + 128;
}
static const uint32_t model_t[] = {CTX0, CTX1, CTX2, CTX3};
void aer_cm_reset(aer_cm *z)
{
    const int nc = __builtin_popcount(model_t[z->cfg >> 4]);
    memset(z->ht, 0, (size_t)1 << z->ht_bits);
    memset(z->mm, 0, (size_t)4 << z->mm_bits);
    memset(z->mm2, 0, (size_t)4 << z->mm_bits);
    memset(&z->r, 0, sizeof z->r);
    z->nflag = z->nfull = 0;
    memset(z->hist, 0, sizeof z->hist);
    z->bias = 1;                         /* absolute position 0 means "none" */
    for (int i = 0; i < MAXC; i++)
        for (int j = 0; j < 256; j++) {
            z->sm[i][j] = j ? sp_t[j] : 32768;
        }
    for (int k = 0; k < NSET; k++)
        for (int i = 0; i < 2048; i++)
            for (int j = 0; j < MAXIN; j++) z->w1[k][i][j] = (int16_t)((j < nc ? W0A : j < nc + 4 ? W0M : 0) << 4);
    for (int i = 0; i < 256; i++) for (int j = 0; j < 8; j++) z->w2[i][j] = j < NSET ? 16384 / NSET : 0;
    for (int i = 0; i < 65536; i++)
        for (int j = 0; j < 45; j++) z->apm1[i][j] = z->apm2[i][j] = (uint16_t)squash((j - 22) * 128);
    for (int i = 0; i < 4096; i++) z->msm[i] = 0x80000000u;
    for (int i = 0; i < 65536; i++) z->o0[i] = 32768;
    for (int i = 0; i < 65536; i++) z->fd[i] = 0xFF000000u;
    for (int i = 0; i < 4096; i++) z->f1[i] = 0xC000;
    for (int i = 0; i < 16384; i++) z->f3[i] = 0xF000;
    for (int k = 0; k < 5; k++) for (int i = 0; i < 1 << FTB; i++) z->fx[k][i] = FXI;
    for (int i = 0; i < 64; i++) { z->fw[i][0] = 8192; for (int k = 1; k < 8; k++) z->fw[i][k] = k < 2 || (k < 7 && (FX >> (k - 2) & 1)) ? 2340 : 0; }
}
aer_cm *aer_cm_new(const aer_allocator *a, unsigned cfg)
{
    size_t m = aer_cm_memory(cfg);
    if (!m) return NULL;
    make_tables();
    void *raw = aer_alloc(a, m);
    if (!raw) return NULL;
    aer_cm *z = raw;
    memset(z, 0, sizeof *z);
    z->a = a ? *a : (aer_allocator){0};
    z->raw = raw; z->cfg = cfg; z->thr = 242;
    z->ht_bits = 16 + (cfg & 15);
    z->mm_bits = z->ht_bits > 24 ? 22 : z->ht_bits - 2;
    z->ht = (uint8_t *)(((uintptr_t)(z + 1) + 63) & ~(uintptr_t)63);
    z->mm = (uint32_t *)(void *)(z->ht + ((size_t)1 << z->ht_bits));
    z->mm2 = z->mm + ((size_t)1 << z->mm_bits);
    aer_cm_reset(z);
    return z;
}
void aer_cm_free(aer_cm *z) { if (z) { aer_allocator a = z->a; aer_dealloc(&a, z->raw); } }
void aer_cm_threshold(aer_cm *z, unsigned thr) { z->thr = thr > 255 ? 255 : thr; }
void aer_cm_counts(const aer_cm *z, uint64_t *flagged, uint64_t *mixed) { *flagged = z->nflag; *mixed = z->nfull; }
void aer_cm_slide(aer_cm *z, uint32_t delta) { z->bias += delta; }

/* ---- hashed slots ---- */
INL uint32_t mix32(uint32_t h) { h ^= h >> 15; h *= 0x9E3779B1u; return h ^ h >> 13; }
/* Slot of 16 bytes: check byte, then 15 states of a nibble tree. Among WAYS neighbours take the one whose
   check matches, else the one with the smallest root state, cleared. Written without branches because
   neither outcome is predictable. Ties go to the first in probe order. */
INL uint8_t *slot(uint8_t *ht, uint32_t mask, uint32_t h)
{
    uint8_t *l = ht + (size_t)((h >> 10) & mask) * 64;
    const uint32_t chk = h & 255, first = (h >> 8) & 3;
    uint32_t best = 0xffffffffu;
#pragma clang loop unroll(full)
    for (uint32_t i = 0; i < WAYS; i++) {
        const uint8_t *s = l + (first ^ i) * 16;
        const uint32_t key = (s[0] == chk ? 0 : 4u + s[1] * 4u) | i;
        best = key < best ? key : best;
    }
    uint8_t *s = l + (first ^ (best & 3)) * 16;
    uint64_t v[2];
    const uint64_t keep = 0 - (uint64_t)(best < 4);
    memcpy(v, s, 16);
    v[0] = (v[0] & keep & ~255ull) | chk;
    v[1] &= keep;
    memcpy(s, v, 16);
    return s;
}

/* ---- context registers ---- */
INL void push(regs *z, uint32_t c, uint32_t apos)        /* apos = absolute position after c */
{
    z->hs = z->hs * (0x2F0B4C47u << 6) + c + 1;          /* bytes older than 6 and 16 shift out */
    z->hl = z->hl * (0x2F0B4C47u << 2) + c + 1;
    z->c8 = z->c8 << 8 | z->c4 >> 24;
    z->c4 = z->c4 << 8 | c;
    if (z->col < 4) z->first = z->first << 8 | c;
    z->indent += (c == ' ' || c == '\t') & (z->indent == z->col);
    z->col++;
    if (word_t[c]) z->word = (z->word + c + 1) * 0x2F0B4C47u;
    else {
        if (z->word) { z->word2 = z->word1; z->word1 = z->word; z->word = 0; }
        z->punct = (z->punct + c + 1) * 0x3D4D51CBu;
        if (c == '\n') { z->lprev = z->lstart; z->lstart = apos; z->col = z->punct = z->indent = z->first = 0; }
    }
}

INL void contexts(regs *z, uint32_t bias, const uint8_t *base, uint32_t lo, uint32_t pos, uint32_t *h, uint32_t mask)
{
    uint32_t c4 = z->c4, c8 = z->c8, c1 = c4 & 255;
    uint32_t up = z->lprev - bias + z->col;
    uint32_t above = z->lprev && z->lstart - z->lprev > z->col && up >= lo && up < pos ? base[up] : 0;
    z->abv = above;
    uint32_t above1 = above && up + 1 < pos ? base[up + 1] : 0;
    int k = 0;
#pragma clang loop unroll(full)
    for (int i = 0; i < MAXC; i++) {
        if (!(mask >> i & 1)) continue;
        uint32_t v = 0, v2 = 0;
        switch (i) {
        case 0: v = c1; break;
        case 1: v = c4 & 0xffff; break;
        case 2: v = c4 & 0xffffff; break;
        case 3: v = c4; break;
        case 4: v = c4; v2 = c8 & 255; break;
        case 5: v = c4; v2 = c8 & 0xffff; break;
        case 6: v = z->word; v2 = c1; break;
        case 7: v = z->word * 3 + z->word1; v2 = c1; break;
        case 8: v = above << 8 | c1; v2 = above1; break;
        case 9: v = above << 16 | (z->col < 255 ? z->col : 255); break;
        case 10: v = c4 & 0xffff00; break;
        case 11: v = z->punct; v2 = c1 | above << 8; break;
        case 12: v = z->word + z->first * 5; v2 = c1; break;
        case 13: v = c4; v2 = c8; break;
        case 14: v = z->indent << 8 | c1; v2 = z->word; break;
        case 15: v = z->first; v2 = z->word * 3 + c1; break;
        case 16: v = z->word * 3 + z->word1; v2 = z->word2 * 5 + c1; break;
        case 17: v = c4 & 0xff00ff00; break;
        case 18: v = above << 24 | (c4 & 0xffff); v2 = above1; break;
        case 19: v = c4 & 0xffffff; v2 = z->word1; break;
        case 20: v = above; v2 = z->word; break;
        case 21: v = z->punct; v2 = z->word; break;
        case 22: v = z->col < 255 ? z->col : 255; v2 = z->indent << 8 | c1; break;
        case 23: break;                                  /* order 0 */
        default: v = z->first; v2 = z->col << 8 | c1; break;
        }
        if (i == ABL_CTX) v = v2 = 0;
        h[k++] = mix32(v * 0x2C1B3C6Du + (v2 + (uint32_t)i * 0x01000193u) * 0x297A2D39u);
    }
}

INL int lenb(uint32_t n)
{
    if (n < 16) return (int)n;
    if (n < 32) return 16 + (int)((n - 16) >> 2);
    int l = 31 - __builtin_clz(n);
    int b = 20 + 2 * (l - 5) + (int)(n >> (l - 1) & 1);
    return b > 31 ? 31 : b;
}

INL int apm_p(const uint16_t *t, int x, int *idx)
{
    int v = x + 2816, i = v >> 7, f = v & 127;
    *idx = i + (f >> 6);
    return (t[i] * (128 - f) + t[i + 1] * f) >> 7;
}

/* Codes one byte with the full model. y8 < 0 decodes. All inputs of a bit are read before the update for
   the previous bit, which lets both successors be fetched while that bit is still being decoded. */
typedef struct { uint64_t x[MAXC / 4]; uint16_t p[MAXC]; uint8_t s[MAXC]; } fetch;   /* x: four inputs a word */
INL void gather(const aer_cm *z, uint8_t *const *sl, uint32_t node, int nc, fetch *f)
{
#pragma clang loop unroll(full)
    for (int i = 0; i < nc; i += 4) {
        uint64_t v = 0;
#pragma clang loop unroll(full)
        for (int k = 0; k < 4; k++) {
            const uint32_t t = sl[i + k][node], p = z->sm[i + k][t];
            v |= (uint64_t)(uint16_t)stretch(p) << (16 * k);
            f->s[i + k] = (uint8_t)t;
            f->p[i + k] = (uint16_t)p;
        }
        f->x[i / 4] = v;
    }
}
INL int code_byte(aer_cm *z, regs *r, coder *cd, const uint8_t *base, uint32_t lo, uint32_t pos, int y8, int expb, int mctx, int fst, uint32_t ctxs)
{
    const int dec = y8 < 0;
    uint32_t h[MAXC];
    uint8_t *sl[MAXC];
    const int nc = __builtin_popcount(ctxs), nin = (nc + 4 + 7) & ~7;
    const uint32_t mask = (1u << (z->ht_bits - 6)) - 1;
    uint8_t *const ht = z->ht;
    fetch f[2];
    memset(f, 0, sizeof f);
    contexts(r, z->bias, base, lo, pos, h, ctxs);
#pragma clang loop unroll(full)
    for (int i = 0; i < nc; i++) PREFETCH(ht + ((h[i] >> 10) & mask) * 64);
    uint32_t c0 = 1, seen = 0;
    const uint32_t c1 = r->c4 & 255, c2 = (r->c4 >> 8) & 255;
#pragma clang loop unroll(full)
    for (int i = 0; i < nc; i++) { sl[i] = slot(ht, mask, h[i]); seen += sl[i][1] != 0; }
    gather(z, sl, 1, nc, &f[0]);
    fetch *g = &f[0];
    const int lr1 = LR1 + (LRX > (int)(r->ncoded >> LRS) ? LRX - (int)(r->ncoded >> LRS) : 0);
    r->ncoded += r->ncoded < 1u << 30;
    const uint32_t ha2 = c1 | c2 << 8;
    const uint32_t msel = expb < 0 ? 0 : mctx & 256 ? 1 : 2 + ((uint32_t)(fst + 2816) >> 7);
    const uint32_t mbase = (mctx & 256 ? (uint32_t)mctx : (uint32_t)(fst + 2816) >> 5) * 8;
#pragma clang loop unroll(full)
    for (int b = 0; b < 8; b++) {
        if (b == 4) {
#pragma clang loop unroll(full)
            for (int i = 0, k = 0; k < MAXC; k++) {
                if (!(ctxs >> k & 1)) continue;
                const uint32_t m = mix32(h[i] + c0 * 0x9E3779B1u);
                /* Same 128-byte pair as the first slot, except for contexts with many successors. */
                if (PAIR >> k & 1) h[i] = ((h[i] ^ 1024) & ~1023u) | (m & 1023);
                else { h[i] = m; PREFETCH(ht + (size_t)((m >> 10) & mask) * 64); }
                i++;
            }
            seen = 0;
#pragma clang loop unroll(full)
            for (int i = 0; i < nc; i++) { sl[i] = slot(ht, mask, h[i]); seen += sl[i][1] != 0; }
            g = &f[0];
            gather(z, sl, 1, nc, g);
        }
        const uint32_t node = b < 4 ? c0 : (c0 & ((1u << (b - 4)) - 1)) | 1u << (b - 4);
        uint32_t *ms = NULL;
        int eb = 0;
        int m0 = 0, m1 = 0;
        if (expb >= 0 && ((uint32_t)(expb | 256) >> (8 - b)) == c0) {
            eb = expb >> (7 - b) & 1;
            ms = &z->msm[(mbase + (uint32_t)b) & 4095];
            int sx = stretch(sm_p(*ms));
            m0 = eb ? sx : -sx;
            m1 = eb ? fst : -fst;
        }
        uint16_t *o0 = &z->o0[c1 << 8 | c0];
        const uint64_t tail = (uint16_t)m0 | (uint64_t)(uint16_t)m1 << 16 | (uint64_t)(uint16_t)stretch(*o0) << 32 | 256ull << 48;
        vec8 x[MAXIN / 8];
#pragma clang loop unroll(full)
        for (int i = 0; i < nin / 4; i += 2)
            x[i / 2] = v_join(i < nc / 4 ? g->x[i] : i == nc / 4 ? tail : 0, i + 1 < nc / 4 ? g->x[i + 1] : i + 1 == nc / 4 ? tail : 0);
        int16_t *w[NSET];
        const int sset[4] = {S0, S1, S2, S3};
#pragma clang loop unroll(full)
        for (int k = 0; k < NSET; k++) {
            uint32_t v;
            switch (sset[k]) {
            case 0: v = c0; break;
            case 1: v = (ms ? msel : 0) * 8 + (uint32_t)b; break;
            case 2: v = c1 * 8 + (uint32_t)b; break;
            case 3: v = seen * 8 + (uint32_t)b; break;
            case 4: v = c2 * 8 + (uint32_t)b; break;
            case 9: v = (uint32_t)b; break;
            case 5: v = (r->col < 255 ? r->col : 255) * 8 + (uint32_t)b; break;
            default: v = (ms ? 256u + (uint32_t)(expb >> (7 - b)) : c0); break;
            }
            w[k] = z->w1[k][v];
        }
        _Alignas(16) int16_t o[8] = {0};
        const vec8 ov = dot4(x, w, nin, o);
        int16_t *wf = z->w2[c0];
        const int sf = dot(&ov, wf, 8);
        const uint32_t pf = squash(sf);
        int i1, i2;
        uint16_t *a1 = z->apm1[c0 | c1 << 8];
        uint16_t *a2 = z->apm2[A2 ? (ms ? (uint32_t)(expb + 1) << 8 & 0xff00 : 0) | c0 : (ha2 * 0x9E3779B1u + c0 * 0x2C1B3C6Du) >> 16];
        const uint32_t p1 = (uint32_t)apm_p(a1, sf, &i1), p2 = (uint32_t)apm_p(a2, sf, &i2);
        const uint32_t p = ABL_NOSSE ? pf : (pf * 2 + p1 + p2 + 2) >> 2;     /* 1..65535 because its parts are */

        /* Fetch the likely successor before the bit is known; a wrong guess is rare and only costs time. */
        const int more = b != 3 && b != 7;
        fetch *const next = &f[(b & 1) ^ 1];
        uint32_t y = dec ? (uint32_t)(sf >= 0) : (uint32_t)y8 >> (7 - b) & 1;
        if (more) gather(z, sl, 2 * node + y, nc, next);
        if (dec) {
            if (__builtin_expect((uint32_t)dec_bit(cd, p) != y, 0)) {
                y ^= 1;
                __asm__ volatile("" : "+r"(y));          /* keep this a branch */
                if (more) gather(z, sl, 2 * node + y, nc, next);
            }
        } else enc_bit(cd, (int)y, p);
        ACCT(1, y, p);

        const int t16 = (int)y << 16, t = y ? 65535 : 0;
#pragma clang loop unroll(full)
        for (int k = 0; k < NSET; k++) train(x, w[k], nin, ((t16 - (int)squash(o[k])) * lr1) >> 5);
        train(&ov, wf, 8, ((t16 - (int)pf) * LR2) >> 5);
        a1[i1] = (uint16_t)(a1[i1] + ((t - a1[i1]) >> APR));
        a2[i2] = (uint16_t)(a2[i2] + ((t - a2[i2]) >> APR));
#pragma clang loop unroll(full)
        for (int i = 0; i < nc; i++) {
            z->sm[i][g->s[i]] = (uint16_t)(g->p[i] + ((t - (int)g->p[i]) >> SMR));
            sl[i][node] = nx_t[g->s[i]][y];
        }
        *o0 = (uint16_t)(*o0 + ((t - (int)*o0) >> O0R));
        if (ms) sm_up(ms, (int)y == eb, 1023);
        if (more) g = next;
        c0 = c0 << 1 | y;
    }
    return (int)(c0 & 255);
}

INL void try_match(regs *r, uint32_t bias, const uint8_t *base, uint32_t lo, uint32_t pos, uint32_t cand, uint32_t minl)
{
    const uint32_t ap = pos + bias, d = ap - cand;
    if (!cand || d - 1 >= pos - lo || cand == r->mptr) return;
    const uint8_t *p = base + pos, *q = p - d;
    uint32_t maxl = pos - lo - d, n = 0;
    if (maxl > VMAX) maxl = VMAX;
    while (n < maxl && p[-1 - (int)n] == q[-1 - (int)n]) n++;
    if (n >= minl && n > r->mlen) { r->mptr = cand; r->mlen = n; r->miss = r->cool = 0; }
}

INL void run(aer_cm *z, coder *cd, const uint8_t *base, uint8_t *wbase, uint32_t lo, uint32_t start, uint32_t end, int dec, uint32_t ctxs)
{
    const uint32_t thr = z->thr << 8;
    enum { NF = 2 + 5 };
    const uint32_t bias = z->bias;
    const unsigned msh = 32 - z->mm_bits;
    regs r = z->r;
    coder k = *cd;
    uint32_t nflag = 0, nfull = 0;
    if (r.mptr && r.mptr - bias - lo >= start - lo) r.mptr = r.mlen = 0;
    for (uint32_t pos = start; pos < end; pos++) {
        const uint32_t ap = pos + bias;
        /* Deep inside a clean match one probability is enough. */
        if (r.mlen >= (uint32_t)DEEP && !r.miss) {
            const uint32_t q = base[r.mptr - bias];
            uint32_t *f = &z->fd[DC == 0 ? (uint32_t)lenb(r.mlen) : DC == 1 ? q << 8 | (r.c4 & 255) : DC == 2 ? (uint32_t)lenb(r.mlen) << 8 | q : (r.c4 * 0x2C1B3C6Du + q * 0x297A2D39u) >> 16];
            const uint32_t p = sm_p(*f) < 65535 ? sm_p(*f) + 1 : 65535;
            int hit;
            if (dec) hit = dec_bit(&k, p);
            else { hit = base[pos] == q; if (ctxs) enc_bit(&k, hit, p); }
            ACCT(2, hit, p);
            sm_up(f, hit, DL);
            z->mm[r.hs >> msh] = z->mm2[r.hl >> msh] = ap;
            uint32_t c = q;
            r.mptr++;
            if (__builtin_expect(hit, 1)) { nflag++; r.mlen += r.mlen < 65535; }
            else {
                nfull++;
                c = !ctxs ? base[pos] : (uint32_t)code_byte(z, &r, &k, base, lo, pos, dec ? -1 : base[pos], (int)q, lenb(r.mlen) | 256, 0, ctxs);
                r.mlen = 0; r.miss = 1; r.cool = 16;
            }
            if (dec) wbase[pos] = (uint8_t)c;
            push(&r, c, ap + 1);
            continue;
        }
        uint32_t *ps = &z->mm[r.hs >> msh], *pl = &z->mm2[r.hl >> msh];
        if (r.mlen < (uint32_t)MSW) {
            if (!ABL_NOLONG) try_match(&r, bias, base, lo, pos, *pl, 32 / LSH - LTOL);
            if (r.mlen < (uint32_t)MSW) try_match(&r, bias, base, lo, pos, *ps, ML1);
        }
        *ps = *pl = ap;
        int expb = -1, c = -1, mctx = 0, fst = 0, sf = 0, hit = -1;
        uint16_t *fp[NF] = {0};
        uint32_t p = 0;
        vec8 x = v_join(0, 0);
        int16_t *fw = NULL;
        if (r.mptr) {
            expb = base[r.mptr - bias];
            const uint32_t lb = (uint32_t)lenb(r.mlen), e = (uint32_t)expb * 0x297A2D39u;
            mctx = (int)(lb | r.miss << 5);
            const uint32_t fv[5] = {r.c4 << 16, r.word, r.c4, r.punct, r.c4 << 8};
            uint64_t xw[2] = {0, 0};
            fp[0] = &z->f1[mctx];
            fp[1] = &z->f3[lb << 8 | (uint32_t)expb];
#pragma clang loop unroll(full)
            for (int i = 0; i < 5; i++)
                fp[2 + i] = FX >> i & 1 ? &z->fx[i][(fv[i] * 0x2C1B3C6Du + e) >> (32 - FTB)] : NULL;
#pragma clang loop unroll(full)
            for (int i = 0; i < NF; i++) if (i < 2 || FX >> (i - 2) & 1) xw[i / 4] |= (uint64_t)(uint16_t)stretch(*fp[i]) << (i % 4 * 16);
            x = v_join(xw[0], xw[1]);
            fw = z->fw[lb];
            sf = dot(&x, fw, 8);
            p = squash(sf);
            if (!ctxs) {
                if (base[pos] == expb) z->hist[p >> 8]++; else nfull++;
                c = base[pos];
            } else if (p >= thr) {
                if (dec) hit = dec_bit(&k, p);
                else { hit = base[pos] == expb; enc_bit(&k, hit, p); }
                ACCT(0, hit, p);
                mctx |= 256;
                nflag += (uint32_t)hit;
                if (hit) c = expb;
            } else fst = sf;
        }
        if (c < 0) {
            nfull++;
            c = !ctxs ? base[pos] : code_byte(z, &r, &k, base, lo, pos, dec ? -1 : base[pos], expb, mctx, fst, ctxs);
        }
        if (fw) {
            hit = c == expb;
#pragma clang loop unroll(full)
            for (int i = 0; i < NF; i++) if (i < 2 || FX >> (i - 2) & 1) {
                const int v = *fp[i];
                *fp[i] = (uint16_t)(v + (((-hit & 65535) - v) >> (i < 2 ? FR1 : FR2)));
            }
            train(&x, fw, 8, (((hit << 16) - (int)p) * LRF) >> 5);
            r.mptr++;
            if (hit) {
                r.mlen += r.mlen < 65535;
                if (r.cool) r.cool--;
                else if (r.miss) { r.miss--; r.cool = 16; }
            } else {
                r.mlen = 0;
                r.cool = 16;
                if (++r.miss > RECOV) r.mptr = 0;
                if (r.miss > 7) r.miss = 7;
            }
        }
        if (dec) wbase[pos] = (uint8_t)c;
        push(&r, (uint32_t)c, ap + 1);
    }
    z->nflag += nflag; z->nfull += nfull;
    z->r = r;
    *cd = k;
}

void aer_cm_probe(aer_cm *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end)
{
    coder c = {0};
    run(z, &c, base, NULL, lo, start, end, 0, 0);
}
int aer_cm_choose(const aer_cm *z, unsigned budget, unsigned *model, unsigned *thr)
{
    static const uint64_t mixed_cost[4] = {MC0, MC1, MC2, MC3};
    uint64_t n = z->nflag + z->nfull, right = 0;
    for (int i = 0; i < 256; i++) right += z->hist[i];
    n += right;
    for (int pass = 0; pass < 2; pass++)            /* second pass: accept any threshold */
        for (int m = 3; m >= 0; m--) {
            uint64_t below = 0;                      /* correct predictions under the threshold are mixed too */
            int best = -1;
            for (int t = 0; t <= TMAX; t++) {
                const uint64_t x = z->nfull + below;
                if (x * mixed_cost[m] + (n - x) * FC <= n * budget) best = t;
                below += z->hist[t];
            }
            if (best >= (pass ? 0 : TMIN)) { *model = (unsigned)m; *thr = (unsigned)best; return 1; }
        }
    *model = 0; *thr = 0;
    return 0;
}
int aer_cm_model(aer_cm *z, unsigned model)
{
    if (model > 3) return 0;
    z->cfg = (z->cfg & 15) | model << 4;
    aer_cm_reset(z);
    return 1;
}
size_t aer_cm_encode(aer_cm *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end, uint8_t *dst, size_t cap)
{
    if (cap < 3) return 0;
    coder c = {0, 0xffffffffu, 0, NULL, NULL, dst + 2, dst + cap, 0};
    dst[0] = (uint8_t)z->cfg;
    dst[1] = (uint8_t)z->thr;
    switch (z->cfg >> 4) {
    case 0: run(z, &c, base, NULL, lo, start, end, 0, CTX0); break;
    case 1: run(z, &c, base, NULL, lo, start, end, 0, CTX1); break;
    case 2: run(z, &c, base, NULL, lo, start, end, 0, CTX2); break;
    default: run(z, &c, base, NULL, lo, start, end, 0, CTX3); break;
    }
    /* Shortest tail that decodes when followed by zeros. */
    if (c.x1) {
        int k = 1;
        uint32_t v;
        for (;; k++) {
            uint32_t m = k == 4 ? 0 : 0xffffffffu >> (8 * k);
            v = c.x1 + m;
            if (v < c.x1) continue;
            v &= ~m;
            if (v <= c.x2) break;
        }
        for (int i = 0; i < k; i++) { if (c.out == c.out_end) return 0; *c.out++ = (uint8_t)(v >> (24 - 8 * i)); }
    }
    return c.full ? 0 : (size_t)(c.out - dst);
}
aer_status aer_cm_decode(aer_cm *z, const uint8_t *src, size_t n, uint8_t *base, uint32_t lo, uint32_t start, uint32_t end)
{
    if (n < 2 || src[0] != z->cfg) return AER_E_CORRUPT;
    z->thr = src[1];
    coder c = {0, 0xffffffffu, 0, src + 2, src + n, NULL, NULL, 0};
    for (int i = 0; i < 4; i++) c.x = c.x << 8 | (c.in < c.in_end ? *c.in++ : 0);
    switch (z->cfg >> 4) {
    case 0: run(z, &c, base, base, lo, start, end, 1, CTX0); break;
    case 1: run(z, &c, base, base, lo, start, end, 1, CTX1); break;
    case 2: run(z, &c, base, base, lo, start, end, 1, CTX2); break;
    default: run(z, &c, base, base, lo, start, end, 1, CTX3); break;
    }
    return AER_OK;
}
#ifdef AER_CM_TUNE
void aer_cm_report(aer_cm *z)
{
    printf(" coded=%.4f flagB=%.0f cmB=%.0f st=%d", (double)z->nfull / (double)(z->nfull + z->nflag),
           z->bits[0] / 8, z->bits[1] / 8, nstates);
}
#endif
