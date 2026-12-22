/* S3-S5: LOCO-inspired coder, integer wavelets, inter-band predictor. Test-only C17 reference.
   Aer variants of published algorithms: no bitstream compatibility with JPEG-LS, ICER or CCSDS. */
#ifndef SPACE_IMAGE_H
#define SPACE_IMAGE_H
#include "rice.h"
#include <stddef.h>

static inline int32_t fdiv(int32_t a, unsigned sh) { /* floor(a / 2^sh) without shifting negatives */
    return a >= 0 ? a >> sh : -(int32_t)(((uint32_t)-(int64_t)a + (1u << sh) - 1) >> sh);
}
static inline int64_t fdiv64(int64_t a, unsigned sh) {
    return a >= 0 ? a >> sh : -(int64_t)(((uint64_t)-a + ((uint64_t)1 << sh) - 1) >> sh);
}

/* ---- adaptive Golomb helper shared by S3 and the subband coder: escape bounds every code ---- */
#define QMAX 24u
static inline void gol_put(BitW *w, uint32_t u, unsigned k, unsigned ub) {
    if (u >> k < QMAX) { bw_unary(w, u >> k); bw_put(w, u, k); }
    else { bw_unary(w, QMAX); bw_put(w, u, ub); }
}
static inline uint32_t gol_get(BitR *r, unsigned k, unsigned ub) {
    uint32_t q = br_unary(r, QMAX);
    return q == QMAX ? br_get(r, ub) : q << k | br_get(r, k);
}

/* ---- S3. One routine for both directions, so encoder and decoder state cannot drift apart. ---- */
enum { L_CTX = 1, L_BIAS = 2, L_RUN = 4 };
typedef struct { int32_t a, b, c, n; } LCtx;
static inline int quant9(int32_t d, int32_t t1, int32_t t2, int32_t t3) {
    int32_t a = d < 0 ? -d : d; int q = !a ? 0 : a < t1 ? 1 : a < t2 ? 2 : a < t3 ? 3 : 4;
    return d < 0 ? -q : q;
}
static inline unsigned gol_k(int32_t a, int32_t n, unsigned kmax) {
    unsigned k = 0; while (k < kmax && ((int64_t)n << k) < a) k++; return k;
}
/* x is w*h samples of `bits` bits; exactly one of bw/br is non-NULL. Returns 0 on success.
   Edges: row above the first = 0; left of column 0 = above; upper-left there = above of the previous
   row's start; upper-right past the end = above. */
static inline int loco_code(uint16_t *x, size_t w, size_t h, unsigned bits, unsigned flags, BitW *bw, BitR *br) {
    if (!w || bits < 2 || bits > 16) return h && w ? -1 : 0;
    const int32_t max = (int32_t)((1u << bits) - 1);
    int32_t s = bits > 8 ? (int32_t)1 << ((bits < 12 ? bits : 12) - 8) : 1;
    int32_t t1 = bits < 8 ? 2 : s * 1 + 2, t2 = bits < 8 ? 3 : s * 4 + 3, t3 = bits < 8 ? 4 : s * 17 + 4;
    LCtx c[368]; int32_t a0 = (max + 33) >> 6; if (a0 < 2) a0 = 2;
    for (int i = 0; i < 368; i++) c[i] = (LCtx){a0, 0, 0, 1};
    unsigned rk = 2;                                 /* adaptive run-length parameter */
    for (size_t y = 0; y < h; y++) for (size_t i = 0; i < w; i++) {
        uint16_t *p = x + y * w + i;
        int32_t B = y ? p[-(ptrdiff_t)w] : 0, A = i ? p[-1] : B, D = y && i + 1 < w ? *(p - w + 1) : B;
        int32_t C = i ? (y ? *(p - w - 1) : 0) : (y > 1 ? *(p - 2 * w) : 0);
        int q1 = quant9(D - B, t1, t2, t3), q2 = quant9(B - C, t1, t2, t3), q3 = quant9(C - A, t1, t2, t3);
        if ((flags & L_RUN) && !q1 && !q2 && !q3 && D == B && B == C && C == A) { /* flat: count repeats of A */
            size_t left = w - i, run = 0;
            if (bw) { while (run < left && p[run] == A) run++; gol_put(bw, (uint32_t)run, rk, 32); }
            else { run = gol_get(br, rk, 32); if (br->err || run > left) return -1; for (size_t j = 0; j < run; j++) p[j] = (uint16_t)A; }
            rk = run >> rk > 1 ? (rk < 15 ? rk + 1 : rk) : run >> rk == 0 && rk ? rk - 1 : rk;
            i += run;
            if (i >= w) break;
            /* the interruption sample is coded below by the normal path, with run state skipped */
            p += run; B = y ? *(p - w) : 0; A = i ? p[-1] : B; D = y && i + 1 < w ? *(p - w + 1) : B;
            C = i ? (y ? *(p - w - 1) : 0) : (y > 1 ? *(p - 2 * w) : 0);
            q1 = quant9(D - B, t1, t2, t3); q2 = quant9(B - C, t1, t2, t3); q3 = quant9(C - A, t1, t2, t3);
        }
        int q = 81 * q1 + 9 * q2 + q3, sg = q < 0 ? -1 : 1;
        LCtx *t = &c[flags & L_CTX ? q * sg : 366];
        if (!(flags & L_CTX)) sg = 1;
        int32_t px = med3(A, B, C);
        if (flags & L_BIAS) { px += sg * t->c; px = px < 0 ? 0 : px > max ? max : px; }
        unsigned k = gol_k(t->a, t->n, bits);
        int32_t e;
        if (bw) { if (*p > max) return -1; e = unzz(map_res(*p, px, bits, M_WRAP)) * sg; gol_put(bw, zz(e), k, bits + 1); }
        else {
            uint32_t u = gol_get(br, k, bits + 1); if (br->err || u > (uint32_t)max + 1) return -1;
            e = unzz(u); int32_t v = px + sg * e; if (v < 0) v += max + 1; else if (v > max) v -= max + 1;
            if (v < 0 || v > max) return -1;
            *p = (uint16_t)v;
        }
        t->a += e < 0 ? -e : e; t->b += e;           /* < 2^16 * 65, no overflow */
        if (t->n == 64) { t->a >>= 1; t->b = fdiv(t->b, 1); t->n >>= 1; }
        t->n++;
        if (t->b <= -t->n) { t->b += t->n; if (t->c > -128) t->c--; if (t->b <= -t->n) t->b = 1 - t->n; }
        else if (t->b > 0) { t->b -= t->n; if (t->c < 127) t->c++; if (t->b > 0) t->b = 0; }
    }
    return 0;
}

/* ---- S4. Reversible integer wavelets on int32, any length >= 1. ---- */
enum { W_53, W_97M, W_A, W_B, W_C, W_D, W_E, W_F, W_Q, W_COUNT };
static const char *const wav_name[] = {"5/3", "9/7m", "icerA", "icerB", "icerC", "icerD", "icerE", "icerF", "icerQ"};
/* ICER Table 1 (JPL 42-155 p. 6) in sixteenths: alpha-1, alpha0, alpha1, beta */
static const int8_t icer_f[7][4] = {{0,4,4,0},{0,4,6,4},{-1,4,8,6},{0,4,5,2},{0,3,8,6},{0,3,9,8},{0,4,4,4}};

static inline size_t mir(ptrdiff_t i, size_t n) { /* whole-sample symmetric extension */
    if (n == 1) return 0;
    ptrdiff_t m = (ptrdiff_t)n - 1; while (i < 0 || i > m) i = i < 0 ? -i : 2 * m - i;
    return (size_t)i;
}
/* Lifting: odd samples minus a function of even ones, then even plus a function of the new odd ones. */
static inline int32_t lift_d(const int32_t *x, size_t n, size_t o, int f) {
    ptrdiff_t i = (ptrdiff_t)o; int32_t a = x[mir(i - 1, n)], b = x[mir(i + 1, n)];
    if (f == W_53) return fdiv(a + b, 1);
    return fdiv(9 * (a + b) - (x[mir(i - 3, n)] + x[mir(i + 3, n)]) + 8, 4); /* 122.0-B-2 Eq. 11 interior and edges */
}
static inline int32_t lift_s(const int32_t *x, size_t n, size_t e, int f) {
    ptrdiff_t i = (ptrdiff_t)e; int32_t a = x[mir(i - 1, n)], b = x[mir(i + 1, n)];
    return f == W_53 ? fdiv(a + b + 2, 2) : -fdiv(-(a + b) + 2, 2); /* the 9/7M form is Eq. 10 */
}
static inline int32_t icer_term(const int32_t *l, const int32_t *d, size_t n, size_t i, const int8_t *g) {
    size_t half = n / 2, nl = (n + 1) / 2;
#define R(j) ((j) < 1 || (j) >= nl ? 0 : l[(j) - 1] - l[j])
    if (i == 0) return nl > 1 ? fdiv(R(1), 2) : 0;
    if (!(n & 1) && i == half - 1) return fdiv(R(i), 2);
    int32_t dn = i + 1 < half ? d[i + 1] : 0;        /* d[(N-1)/2] = 0 for odd N */
    if (i == 1 && g[0]) return fdiv(2 * R(1) + 3 * R(2) - 2 * dn + 4, 3);
    return fdiv(g[0] * R(i - 1) + g[1] * R(i) + g[2] * R(i + 1) - g[3] * dn + 8, 4);
#undef R
}
/* v holds n values; afterwards ceil(n/2) low-pass then floor(n/2) high-pass. t is scratch of n. */
static inline void wav_fwd(int32_t *v, size_t n, int f, int32_t *t) {
    size_t nl = (n + 1) / 2, nh = n / 2;
    if (n < 2) return;
    if (f <= W_97M) {
        for (size_t i = 1; i < n; i += 2) v[i] -= lift_d(v, n, i, f);
        for (size_t i = 0; i < n; i += 2) v[i] += lift_s(v, n, i, f);
        for (size_t i = 0; i < nl; i++) t[i] = v[2 * i];
        for (size_t i = 0; i < nh; i++) t[nl + i] = v[2 * i + 1];
    } else {
        for (size_t i = 0; i < nh; i++) { t[i] = fdiv(v[2 * i] + v[2 * i + 1], 1); t[nl + i] = v[2 * i] - v[2 * i + 1]; }
        if (n & 1) t[nl - 1] = v[n - 1];
        for (size_t i = 0; i < nh; i++) t[nl + i] -= icer_term(t, t + nl, n, i, icer_f[f - W_A]); /* uses d[i+1], not yet changed */
    }
    memcpy(v, t, n * sizeof *v);
}
static inline void wav_inv(int32_t *v, size_t n, int f, int32_t *t) {
    size_t nl = (n + 1) / 2, nh = n / 2;
    if (n < 2) return;
    if (f <= W_97M) {
        for (size_t i = 0; i < nl; i++) t[2 * i] = v[i];
        for (size_t i = 0; i < nh; i++) t[2 * i + 1] = v[nl + i];
        for (size_t i = 0; i < n; i += 2) t[i] -= lift_s(t, n, i, f);
        for (size_t i = 1; i < n; i += 2) t[i] += lift_d(t, n, i, f);
    } else {
        for (size_t i = nh; i-- > 0;) v[nl + i] += icer_term(v, v + nl, n, i, icer_f[f - W_A]); /* decreasing order */
        for (size_t i = 0; i < nh; i++) { int32_t d = v[nl + i]; t[2 * i] = v[i] + fdiv(d + 1, 1); t[2 * i + 1] = t[2 * i] - d; }
        if (n & 1) t[n - 1] = v[nl - 1];
    }
    memcpy(v, t, n * sizeof *v);
}
#define COEF_MAX ((int32_t)1 << 24) /* PROOFS.md section 6: one inverse level from here stays inside int32 */
static inline int wav_range(const int32_t *v, size_t w, size_t ww, size_t hh) {
    for (size_t y = 0; y < hh; y++) for (size_t x = 0; x < ww; x++) if (v[y * w + x] > COEF_MAX || v[y * w + x] < -COEF_MAX) return -1;
    return 0;
}
static inline int wav2d(int32_t *v, size_t w, size_t h, unsigned levels, int f, int inverse) {
    size_t m = w > h ? w : h; int32_t *t = malloc((2 * m + 1) * sizeof *t); if (!t) return -1;
    int32_t *c = t + m;
    for (unsigned s = 0; s < levels; s++) {
        unsigned l = inverse ? levels - 1 - s : s; size_t ww = w, hh = h;
        for (unsigned j = 0; j < l; j++) { ww = (ww + 1) / 2; hh = (hh + 1) / 2; }
        if (wav_range(v, w, ww, hh)) { free(t); return -1; }
        for (int pass = 0; pass < 2; pass++) {
            if (pass == inverse) for (size_t y = 0; y < hh; y++) (inverse ? wav_inv : wav_fwd)(v + y * w, ww, f, t);
            else for (size_t x = 0; x < ww; x++) {
                for (size_t y = 0; y < hh; y++) c[y] = v[y * w + x];
                (inverse ? wav_inv : wav_fwd)(c, hh, f, t);
                for (size_t y = 0; y < hh; y++) v[y * w + x] = c[y];
            }
        }
    }
    free(t); return 0;
}
/* Subband coefficients: adaptive Golomb with 16 activity contexts from decoded neighbours. */
static inline int coef_code(int32_t *v, size_t w, size_t x0, size_t y0, size_t ww, size_t hh, BitW *bw, BitR *br) {
    LCtx c[16]; for (int i = 0; i < 16; i++) c[i] = (LCtx){(int32_t)1 << (i / 2), 0, 0, 1};
    for (size_t y = 0; y < hh; y++) for (size_t x = 0; x < ww; x++) {
        int32_t *p = v + (y0 + y) * w + x0 + x; uint64_t act = 0;
#define AB(q) ((uint64_t)((q) < 0 ? -(int64_t)(q) : (q)))
        if (x) act += 2 * AB(p[-1]);
        if (y) { act += 2 * AB(*(p - w)); if (x + 1 < ww) act += AB(*(p - w + 1)); if (x) act += AB(*(p - w - 1)); }
        unsigned i = act ? 1 + ilog2_u64(act) : 0; LCtx *t = &c[i > 15 ? 15 : i]; unsigned k = gol_k(t->a, t->n, 20);
        if (bw) { if (AB(*p) > 1u << 23) return -1; gol_put(bw, zz(*p), k, 32); } else { uint32_t u = gol_get(br, k, 32); if (br->err || u > 1u << 24) return -1; *p = unzz(u); }
        t->a += (int32_t)AB(*p); if (t->n == 64) { t->a >>= 1; t->n >>= 1; } t->n++;
#undef AB
    }
    return 0;
}
/* Whole image: LL is offset by its first value's predictor chain (left/above), other bands direct. */
static inline int wav_code(int32_t *v, size_t w, size_t h, unsigned levels, BitW *bw, BitR *br) {
    size_t lw[17], lh[17]; if (levels > 16) return -1;
    lw[0] = w; lh[0] = h; for (unsigned l = 0; l < levels; l++) { lw[l + 1] = (lw[l] + 1) / 2; lh[l + 1] = (lh[l] + 1) / 2; }
    size_t a = lw[levels], b = lh[levels];
#define NB(x, y) ((x) ? v[(y) * w + (x) - 1] : (y) ? v[((y) - 1) * w] : 0)
    if (bw) for (size_t y = b; y-- > 0;) for (size_t x = a; x-- > 0;) v[y * w + x] -= NB(x, y);
    if (coef_code(v, w, 0, 0, a, b, bw, br)) return -1;
    if (br) for (size_t y = 0; y < b; y++) for (size_t x = 0; x < a; x++) { int32_t *p = &v[y * w + x]; *p += NB(x, y); if (*p > COEF_MAX || *p < -COEF_MAX) return -1; }
#undef NB
    for (unsigned l = levels; l-- > 0;) {
        size_t a1 = lw[l + 1], b1 = lh[l + 1], dw = lw[l] - a1, dh = lh[l] - b1;
        if (coef_code(v, w, a1, 0, dw, b1, bw, br) || coef_code(v, w, 0, b1, a1, dh, bw, br) || coef_code(v, w, a1, b1, dw, dh, bw, br)) return -1;
    }
    return 0;
}

/* ---- S5. Adaptive inter-band prediction with the arithmetic of 123.0-B-2 sections 4.4-4.7, 4.10.
   Lossless settings, wide neighbour-oriented sums, full mode, R = 64, zero exponent offsets.
   BSQ order; cube[z][y][x]; weights reset at each band; P previous bands. ---- */
typedef struct { unsigned bits, P, omega; int vmin, vmax; unsigned tinc, column; } SpecCfg; /* tinc is log2; column = Eq. 22 sums, reduced mode */
static const SpecCfg spec_default = {16, 3, 13, -1, 3, 6, 0};
static inline int32_t local_sum(const uint16_t *s, size_t w, size_t y, size_t x, unsigned column) { /* Eq. 20 or 22; w >= 2 */
    const uint16_t *p = s + y * w + x;
    if (column && y) return 4 * (int32_t)*(p - w);
    if (!y) return 4 * (int32_t)p[-1];
    const uint16_t *u = p - w;
    if (!x) return 2 * ((int32_t)u[0] + u[1]);
    return x + 1 < w ? (int32_t)p[-1] + u[-1] + u[0] + u[1] : (int32_t)p[-1] + u[-1] + 2 * (int32_t)u[0];
}
/* Encodes when u is output (dec = 0), reconstructs s from u when dec = 1. u holds mapped residuals. */
static inline int spec_band(uint16_t *cube, size_t w, size_t h, size_t z, const SpecCfg *c, uint32_t *u, int dec) {
    if (w < 2 || c->bits < 2 || c->bits > 16 || c->P > 15 || c->omega < 4 || c->omega > 19) return -1;
    uint16_t *s = cube + z * w * h; const int32_t max = (int32_t)((1u << c->bits) - 1), mid = (int32_t)1 << (c->bits - 1);
    unsigned P = z < c->P ? (unsigned)z : c->P; const int64_t wm = (int64_t)1 << (c->omega + 2);
    int64_t W[18] = {0}, U[18];
    for (unsigned i = 0; i < P; i++) W[3 + i] = i ? fdiv64(W[2 + i], 3) : (int64_t)7 << (c->omega - 3); /* 7/8, then /8 */
    for (size_t y = 0, t = 0; y < h; y++) for (size_t x = 0; x < w; x++, t++) {
        int64_t st; int32_t sum = 0; /* st = double-resolution prediction */
        if (!t) st = P ? 2 * (int64_t)cube[(z - 1) * w * h] : 2 * (int64_t)mid;
        else {
            sum = local_sum(s, w, y, x, c->column); const uint16_t *p = s + t;
            const int dir = y && !c->column; /* reduced mode: no directional differences */
            U[0] = dir ? 4 * (int64_t)*(p - w) - sum : 0;
            U[1] = dir ? 4 * (int64_t)(x ? p[-1] : *(p - w)) - sum : 0;
            U[2] = dir ? 4 * (int64_t)(x ? *(p - w - 1) : *(p - w)) - sum : 0;
            for (unsigned i = 0; i < P; i++) { const uint16_t *o = cube + (z - 1 - i) * w * h; U[3 + i] = 4 * (int64_t)o[t] - local_sum(o, w, y, x, c->column); }
            int64_t d = 0; for (unsigned i = 0; i < 3 + P; i++) d += W[i] * U[i]; /* |d| < 18 * 2^21 * 2^19 < 2^45 */
            int64_t H = d + (((int64_t)sum - 4 * (int64_t)mid) * ((int64_t)1 << c->omega)) + ((int64_t)mid << (c->omega + 2)) + ((int64_t)1 << (c->omega + 1));
            int64_t top = ((int64_t)max << (c->omega + 2)) + ((int64_t)1 << (c->omega + 1));
            H = H < 0 ? 0 : H > top ? top : H; st = H >> (c->omega + 1);
        }
        int32_t pr = (int32_t)(st >> 1);
        /* Eq. 55: sign convention follows the parity of st */
        int32_t th = pr < max - pr ? pr : max - pr, q;
        if (!dec) { q = (int32_t)s[t] - pr; if (s[t] > max) return -1; int32_t a = q < 0 ? -q : q; int neg = st & 1 ? q > 0 : q < 0;
            u[t] = a > th ? (uint32_t)(a + th) : (uint32_t)(neg ? 2 * a - 1 : 2 * a); }
        else { if (u[t] > (uint32_t)max) return -1;
            int32_t m = (int32_t)u[t];
            if (m > 2 * th) { int32_t a = m - th; q = pr <= max - pr ? a : -a; }
            else { int32_t a = (m + 1) / 2; int neg = m & 1; q = (st & 1 ? !neg : neg) ? -a : a; }
            int32_t v = pr + q; if (v < 0 || v > max) return -1;
            s[t] = (uint16_t)v; }
        if (t) {
            int64_t e = 2 * (int64_t)s[t] - st; int sg = e >= 0 ? 1 : -1;
            int64_t r = c->vmin + (((int64_t)t - (int64_t)w) >= 0 ? ((int64_t)t - (int64_t)w) >> c->tinc : -1);
            r = r < c->vmin ? c->vmin : r > c->vmax ? c->vmax : r; r += (int64_t)c->bits - c->omega;
            for (unsigned i = 0; i < 3 + P; i++) {
                int64_t n = sg * U[i]; n = r >= 0 ? fdiv64(n, (unsigned)r) : n * ((int64_t)1 << -r);
                n = W[i] + fdiv64(n + 1, 1); W[i] = n < -wm ? -wm : n > wm - 1 ? wm - 1 : n;
            }
        }
    }
    return 0;
}
#endif
