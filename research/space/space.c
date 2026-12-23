/* Spacecraft experiment driver. Test-only C17. Every measured row is decoded and compared.
   space mastcam FILE.DAT HUFFMAN_TABLE.TXT W H OUT     decode flight lossless stream to 8-bit mosaic
   space be16 FILE OFFSET W H BANDS bil|bsq BITS OUT    16-bit big-endian samples to canonical samples
   space rebuild FILE RAW OFFSET W H BANDS              do the canonical samples rebuild the original file?
   space pgm RAW W H BITS OUT                           canonical samples to PGM for image baselines
   space planes RAW W H BITS OUT                        2x2 mosaic to four stacked colour planes
   space spectral NAME RAW W H BANDS BITS               wavelet across bands on and off, CSV with total CPU seconds
   space bench NAME RAW W H BANDS BITS MOSAIC           ablation rows as CSV
   Canonical samples: BSQ order, one byte when BITS <= 8, else two bytes little-endian. */
#include "image.h"
#include <stdio.h>
#include <time.h>
static void die(const char *s) { fprintf(stderr, "space: %s\n", s); exit(1); }
static void *xm(size_t n) { void *p = calloc(1, n + 1); if (!p) die("out of memory"); return p; }
static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) die(p);
    fseek(f, 0, SEEK_END); long l = ftell(f); if (l < 0 || l > 1 << 28) die("size");
    rewind(f); uint8_t *b = xm((size_t)l); *n = (size_t)l; if (fread(b, 1, *n, f) != *n) die("read"); fclose(f); return b;
}
static void spit(const char *p, const void *b, size_t n) { FILE *f = fopen(p, "wb"); if (!f || fwrite(b, 1, n, f) != n || fclose(f)) die("write"); }
static size_t num(const char *s) { char *e; unsigned long long v = strtoull(s, &e, 10); if (*e || !*s || v > 1u << 28) die("bad number"); return (size_t)v; }
static void put_samples(const char *p, const uint16_t *x, size_t n, unsigned bits) {
    uint8_t *b = xm(2 * n); size_t k = 0;
    for (size_t i = 0; i < n; i++) { b[k++] = (uint8_t)x[i]; if (bits > 8) b[k++] = (uint8_t)(x[i] >> 8); }
    spit(p, b, k); free(b);
}
static uint16_t *get_samples(const char *p, size_t n, unsigned bits) {
    size_t l; uint8_t *b = slurp(p, &l); if (l != n * (bits > 8 ? 2 : 1)) die("sample file has the wrong size");
    uint16_t *x = xm(2 * n);
    for (size_t i = 0; i < n; i++) { x[i] = bits > 8 ? (uint16_t)(b[2 * i] | b[2 * i + 1] << 8) : b[i]; if (x[i] >> bits) die("sample exceeds depth"); }
    free(b); return x;
}
/* Original decoder written from the format description: 64-byte mini-header, then per 8 rows four
   colour runs, each = sync ffff0000, first differences mod 256 (Huffman), pad to 32 bits. */
static void mastcam(char **a) {
    size_t n, tn, W = num(a[2]), H = num(a[3]); uint8_t *f = slurp(a[0], &n); char *t = (char *)slurp(a[1], &tn);
    uint8_t tab[3][256]; const char *hd[] = {"TREE FLAGS", "LEFT LEAVES", "RIGHT LEAVES"}; char *q = t;
    for (int k = 0; k < 3; k++) {
        q = strstr(q, hd[k]); if (!q) die("table");
        for (int i = 0; i < 255; i++) { q = strstr(q, "0x"); if (!q) die("table"); tab[k][i] = (uint8_t)strtoul(q, &q, 16); }
    }
    if (n < 64 || W % 2 || H % 8 || W * H > 1u << 24) die("geometry");
    uint8_t *o = xm(W * H); BitR r = {.p = f + 64, .n = n - 64};
    for (size_t y = 0; y < H; y += 8) for (int c = 0; c < 4; c++) {
        if (br_get(&r, 32) != 0xffff0000u) die("lost sync");
        uint8_t prev = 0;
        for (size_t i = 0; i < 2 * W; i++) {
            unsigned node = 0; for (int d = 0;; d++) { unsigned b = br_bit(&r); if (r.err || d > 255) die("truncated");
                unsigned v = tab[1 + b][node]; if (!(tab[0][node] >> b & 1)) { prev = (uint8_t)(prev + v); break; } node = v; if (node > 254) die("table"); }
            o[(y + 2 * (i / (W / 2)) + (size_t)(c / 2)) * W + 2 * (i % (W / 2)) + (size_t)(c % 2)] = prev;
        }
        while (r.pos & 31) br_bit(&r);
    }
    /* Re-encode with the same tree. An identical stream means the samples alone rebuild the flight file. */
    uint32_t code[256]; uint8_t len[256] = {0}; uint32_t st[512], sc[512]; uint8_t sl[512]; int sp = 1; st[0] = 0; sc[0] = 0; sl[0] = 0;
    while (sp) { sp--; uint32_t nd = st[sp], c0 = sc[sp]; uint8_t l0 = sl[sp];
        for (unsigned b = 0; b < 2; b++) { unsigned v = tab[1 + b][nd]; uint32_t c1 = c0 << 1 | b; if (l0 > 30) die("table depth");
            if (tab[0][nd] >> b & 1) { if (sp > 510 || v > 254) die("table"); st[sp] = v; sc[sp] = c1; sl[sp++] = (uint8_t)(l0 + 1); } else { code[v] = c1; len[v] = (uint8_t)(l0 + 1); } } }
    uint8_t *e = xm(n); BitW w = {.p = e, .cap = n};
    for (size_t y = 0; y < H; y += 8) for (int c = 0; c < 4; c++) { uint8_t prev = 0; bw_put(&w, 0xffff0000u, 32);
        for (size_t i = 0; i < 2 * W; i++) { uint8_t v = o[(y + 2 * (i / (W / 2)) + (size_t)(c / 2)) * W + 2 * (i % (W / 2)) + (size_t)(c % 2)], d = (uint8_t)(v - prev); prev = v; if (!len[d]) die("no code"); bw_put(&w, code[d], len[d]); }
        bw_flush(&w); while (w.n & 3) bw_put(&w, 0, 8); }
    size_t used = (size_t)(r.pos / 8), diff = 0; for (size_t i = 0; i < used; i++) diff += e[i] != f[64 + i]; int zt = 1; for (size_t i = 64 + used; i < n; i++) zt &= !f[i];
    spit(a[4], o, W * H); printf("%zu samples, %zu of %zu file bytes used; re-encode %s (%zu bytes differ); tail %s\n", W * H, used + 64, n, w.n == used && !diff && !w.err ? "IDENTICAL" : "differs", diff, zt ? "zero" : "nonzero");
}
static void be16(char **a) {
    size_t n, off = num(a[1]), W = num(a[2]), H = num(a[3]), Z = num(a[4]); unsigned bits = (unsigned)num(a[6]); uint8_t *f = slurp(a[0], &n);
    if (off + 2 * W * H * Z > n || bits > 16) die("geometry");
    uint16_t *x = xm(2 * W * H * Z); unsigned mx = 0;
    for (size_t z = 0; z < Z; z++) for (size_t y = 0; y < H; y++) for (size_t i = 0; i < W; i++) {
        size_t s = !strcmp(a[5], "bil") ? (y * Z + z) * W + i : (z * H + y) * W + i; const uint8_t *p = f + off + 2 * s;
        uint16_t v = (uint16_t)(p[0] << 8 | p[1]); x[(z * H + y) * W + i] = v; if (v > mx) mx = v;
    }
    if (mx >> bits) die("sample exceeds declared depth");
    put_samples(a[7], x, W * H * Z, bits); printf("%zu samples, max %u\n", W * H * Z, mx);
}
/* Reassembly check: header + 16-bit big-endian samples (line-interleaved bands) + tail must equal the original file. */
static void rebuild(char **a) {
    size_t n, r, off = num(a[2]), W = num(a[3]), H = num(a[4]), Z = num(a[5]), N = W * H * Z; uint8_t *f = slurp(a[0], &n), *x = slurp(a[1], &r);
    int two = r == 2 * N; if ((!two && r != N) || off + 2 * N > n) die("geometry");
    for (size_t y = 0, k = 0; y < H; y++) for (size_t z = 0; z < Z; z++) for (size_t i = 0; i < W; i++, k++) {
        size_t s = (z * H + y) * W + i; if (f[off + 2 * k] != (two ? x[2 * s + 1] : 0) || f[off + 2 * k + 1] != x[two ? 2 * s : s]) die("reassembly differs"); }
}
static void planes(const uint16_t *x, size_t W, size_t H, uint16_t *o) {
    size_t k = 0; for (size_t c = 0; c < 4; c++) for (size_t y = c / 2; y < H; y += 2) for (size_t i = c % 2; i < W; i += 2) o[k++] = x[y * W + i];
}
static void unplanes(const uint16_t *o, size_t W, size_t H, uint16_t *x) {
    size_t k = 0; for (size_t c = 0; c < 4; c++) for (size_t y = c / 2; y < H; y += 2) for (size_t i = c % 2; i < W; i += 2) x[y * W + i] = o[k++];
}
/* ---- transmitted-table Huffman of 8-bit wrapped residuals. 128-byte table of 4-bit lengths. ---- */
static void huff_len(const uint32_t *f0, uint8_t *len) {
    uint32_t f[256]; memcpy(f, f0, sizeof f);
    for (;;) { uint64_t w[512]; int par[512], m = 256, live = 0; for (int i = 0; i < 256; i++) { w[i] = f[i]; par[i] = -1; live += f[i] > 0; }
        memset(len, 0, 256); if (live < 2) { for (int i = 0; i < 256; i++) len[i] = f[i] > 0; return; }
        for (; live > 1; live--) { int a = -1, b = -1; for (int i = 0; i < m; i++) if (w[i]) { if (a < 0 || w[i] < w[a]) { b = a; a = i; } else if (b < 0 || w[i] < w[b]) b = i; }
            w[m] = w[a] + w[b]; w[a] = w[b] = 0; par[a] = par[b] = m; par[m++] = -1; }
        int mx = 0; for (int i = 0; i < 256; i++) if (f[i]) { int d = 0; for (int j = i; par[j] >= 0; j = par[j]) d++; len[i] = (uint8_t)(d > 255 ? 255 : d); if (d > mx) mx = d; }
        if (mx <= 15) return;
        for (int i = 0; i < 256; i++) if (f[i]) f[i] = (f[i] + 1) / 2; /* flatten until codes fit 15 bits */
    }
}
static size_t huff(const uint16_t *x, size_t n, size_t row, unsigned pred, uint8_t *z, size_t cap, uint16_t *y) {
    uint32_t fr[256] = {0}, code[256], cnt[17] = {0}, nx[17] = {0}; uint8_t len[256]; BitW w = {.p = z, .cap = cap};
    for (size_t i = 0; i < n; i++) fr[(uint8_t)(x[i] - predict(x, i, pred, 1, row, 255))]++;
    huff_len(fr, len); for (int i = 0; i < 256; i++) { cnt[len[i]]++; bw_put(&w, len[i], 4); } cnt[0] = 0;
    for (int l = 1; l <= 15; l++) nx[l] = (nx[l - 1] + cnt[l - 1]) << 1;
    uint32_t first[17]; memcpy(first, nx, sizeof first); for (int i = 0; i < 256; i++) code[i] = len[i] ? nx[len[i]]++ : 0;
    for (size_t i = 0; i < n; i++) { uint8_t e = (uint8_t)(x[i] - predict(x, i, pred, 1, row, 255)); bw_put(&w, code[e], len[e]); }
    bw_flush(&w); if (w.err) die("huff overflow");
    BitR r = {.p = z, .n = w.n}; uint8_t sym[256]; int k = 0; uint32_t base[17] = {0}; for (int i = 0; i < 256; i++) len[i] = (uint8_t)br_get(&r, 4);
    for (int l = 1; l <= 15; l++) { base[l] = (uint32_t)k; for (int i = 0; i < 256; i++) if (len[i] == l) sym[k++] = (uint8_t)i; }
    for (size_t i = 0; i < n; i++) { uint32_t c = 0; int l = 0; do { c = c << 1 | br_bit(&r); l++; } while (l < 15 && (c < first[l] || c - first[l] >= cnt[l])); if (r.err) die("huff"); y[i] = (uint8_t)(sym[base[l] + c - first[l]] + predict(y, i, pred, 1, row, 255)); }
    return w.n;
}
/* ---- context-modelled bit planes over wavelet coefficients (EBCOT/ICER-like idea, own contexts) ---- */
typedef struct { uint32_t lo, hi, v; uint8_t *p; size_t n, cap; int dec; } Ac;
static int ac_bit(Ac *a, uint16_t *q, int y) {
    uint32_t mid = a->lo + (uint32_t)(((uint64_t)(a->hi - a->lo) * *q) >> 16);
    if (a->dec) y = a->v <= mid;
    if (y) a->hi = mid; else a->lo = mid + 1;
    while (!((a->lo ^ a->hi) >> 24)) { if (a->dec) a->v = a->v << 8 | (a->n < a->cap ? a->p[a->n] : 0); else if (a->n < a->cap) a->p[a->n] = (uint8_t)(a->hi >> 24); a->n++; a->lo <<= 8; a->hi = a->hi << 8 | 255; }
    *q = (uint16_t)(*q + (((y ? 65535 - 32 : 32) - (int)*q) / 32)); return y;
}
static void band_planes(int32_t *v, size_t w, size_t x0, size_t y0, size_t ww, size_t hh, Ac *a) {
    uint16_t pr[80], raw = 32768; for (int i = 0; i < 80; i++) pr[i] = 32768;
    int32_t *b = v + y0 * w + x0; int top = 0;
    if (!a->dec) for (size_t y = 0; y < hh; y++) for (size_t x = 0; x < ww; x++) { int32_t m = abs(b[y * w + x]); while (m >> top) top++; }
    int t = 0; for (int i = 4; i >= 0; i--) { raw = 32768; t |= ac_bit(a, &raw, top >> i & 1) << i; }
    top = t;
    uint8_t *sg = xm((ww + 2) * (hh + 2)), *st = sg + ww + 3; size_t sw = ww + 2; int32_t *mag = xm(4 * ww * hh); /* st: 0 none, 1 new, 2 older */
    for (int pl = top; pl-- > 0;) for (size_t y = 0; y < hh; y++) for (size_t x = 0; x < ww; x++) {
        uint8_t *s = st + y * sw + x; int32_t *m = mag + y * ww + x, c = b[y * w + x]; int bit = a->dec ? 0 : abs(c) >> pl & 1;
        int hn = !!s[-1] + !!s[1], vn = !!*(s - sw) + !!s[sw], dn = !!*(s - sw - 1) + !!*(s - sw + 1) + !!s[sw - 1] + !!s[sw + 1];
        if (!*s) { if (ac_bit(a, &pr[hn * 15 + vn * 5 + dn], bit)) { raw = 32768; int neg = ac_bit(a, &raw, c < 0); *m = (int32_t)1 << pl; *s = 1; if (a->dec) b[y * w + x] = neg ? -1 : 1; } else if (a->dec && pl == top - 1) b[y * w + x] = 0; }
        else { *m |= ac_bit(a, &pr[45 + (*s == 1 ? (hn + vn + dn > 0) : 2 + (hn + vn + dn > 4))], bit) << pl; *s = 2; }
    }
    if (a->dec) for (size_t y = 0; y < hh; y++) for (size_t x = 0; x < ww; x++) { int32_t *c = &b[y * w + x]; *c = !mag[y * ww + x] ? 0 : *c < 0 ? -mag[y * ww + x] : mag[y * ww + x]; }
    free(sg); free(mag);
}
static size_t planes_code(int32_t *v, size_t w, size_t h, unsigned lev, uint8_t *z, size_t cap, int dec) {
    Ac a = {.hi = 0xffffffffu, .p = z, .cap = cap, .dec = dec}; if (dec) for (int i = 0; i < 4; i++) { a.v = a.v << 8 | (a.n < cap ? z[a.n] : 0); a.n++; }
    size_t lw[9] = {w}, lh[9] = {h}; for (unsigned l = 0; l < lev; l++) { lw[l + 1] = (lw[l] + 1) / 2; lh[l + 1] = (lh[l] + 1) / 2; }
    size_t A = lw[lev], B = lh[lev];
#define NB(x, y) ((x) ? v[(y) * w + (x) - 1] : (y) ? v[((y) - 1) * w] : 0)
    if (!dec) for (size_t y = B; y-- > 0;) for (size_t x = A; x-- > 0;) v[y * w + x] -= NB(x, y);
    band_planes(v, w, 0, 0, A, B, &a);
    if (dec) for (size_t y = 0; y < B; y++) for (size_t x = 0; x < A; x++) v[y * w + x] += NB(x, y);
    for (unsigned l = lev; l-- > 0;) { size_t a1 = lw[l + 1], b1 = lh[l + 1]; band_planes(v, w, a1, 0, lw[l] - a1, b1, &a); band_planes(v, w, 0, b1, a1, lh[l] - b1, &a); band_planes(v, w, a1, b1, lw[l] - a1, lh[l] - b1, &a); }
    if (!dec) { for (int i = 0; i < 4; i++) { if (a.n < cap) z[a.n] = (uint8_t)(a.lo >> 24); a.n++; a.lo <<= 8; } if (a.n > cap) die("plane overflow"); }
    return a.n;
}
/* ---- bench ---- */
static const char *nm; static size_t N; static unsigned BT;
static double cpu(void) { return (double)clock() / CLOCKS_PER_SEC; }
#define HDR 8 /* shape, depth and method charged to every row of ours */
static void row(const char *grp, const char *pred, const char *map, const char *ent, size_t bytes, double te, double td) {
    double m = (double)N * (BT > 8 ? 2 : 1) / 1048576;
    printf("%s,%zu,%u,%s,%s,%s,%s,%zu,%.4f,%.1f,%.1f\n", nm, N, BT, grp, pred, map, ent, bytes, 8.0 * (double)bytes / (double)N, m / (te + 1e-9), m / (td + 1e-9));
}
static uint8_t *zb; static size_t zc; static uint16_t *yb;
static size_t rice_row(const uint16_t *x, const RiceCfg *c, const char *grp, int show) {
    double t0 = cpu(); size_t z = rice_encode(x, N, c, zb, zc, NULL); double t1 = cpu();
    if (!z || rice_decode(zb, z, yb, N) || memcmp(x, yb, 2 * N)) die("rice mismatch");
    double t2 = cpu(); char e[32]; snprintf(e, sizeof e, "rice J=%u", 8u << c->jidx); if (show) row(grp, pred_name[c->pred], map_name[c->map], e, z + HDR, t1 - t0, t2 - t1); return z;
}
static void loco_row(const uint16_t *x, size_t w, size_t h, size_t k, unsigned fl, size_t strips, const char *grp) {
    double t0 = cpu(); BitW bw = {.p = zb, .cap = zc}; size_t sh = (h + strips - 1) / strips, cnt = 0, mxs = 0;
    size_t *end = xm((k * strips + 1) * sizeof *end);
    for (size_t p = 0; p < k; p++) for (size_t y = 0; y < h; y += sh) { size_t b0 = bw.n; if (loco_code((uint16_t *)(uintptr_t)(x + (p * h + y) * w), w, h - y < sh ? h - y : sh, BT, fl, &bw, NULL)) die("loco"); bw_flush(&bw); end[cnt++] = bw.n; if (bw.n - b0 > mxs) mxs = bw.n - b0; }
    double t1 = cpu(); if (bw.err) die("loco overflow");
    size_t c = 0, b0 = 0; for (size_t p = 0; p < k; p++) for (size_t y = 0; y < h; y += sh) { BitR r = {.p = zb + b0, .n = end[c] - b0}; if (loco_code(yb + (p * h + y) * w, w, h - y < sh ? h - y : sh, BT, fl, NULL, &r)) die("loco decode"); b0 = end[c++]; }
    if (memcmp(x, yb, 2 * N)) die("loco mismatch"); double t2 = cpu();
    char e[80]; snprintf(e, sizeof e, "golomb%s%s%s", fl & 1 ? "+ctx" : "", fl & 2 ? "+bias" : "", fl & 4 ? "+run" : ""); char g[64]; snprintf(g, sizeof g, strips > 1 ? "%s/%zu strips (max %zu B)" : "%s", grp, strips, mxs);
    row(g, "med", "wrap", e, bw.n + HDR + 4 * (cnt - 1), t1 - t0, t2 - t1); free(end); /* 4-byte length per extra segment */
}
static void wav_row(const uint16_t *x, size_t w, size_t h, size_t k, int f, unsigned lev, int bp, const char *grp) {
    int32_t *v = xm(4 * w * h); size_t tot = 0; double te = 0, td = 0;
    for (size_t p = 0; p < k; p++) {
        double t0 = cpu(); for (size_t i = 0; i < w * h; i++) v[i] = x[p * w * h + i];
        size_t n; if (wav2d(v, w, h, lev, f, 0)) die("wav");
        if (bp) n = planes_code(v, w, h, lev, zb, zc, 0); else { BitW bw = {.p = zb, .cap = zc}; wav_code(v, w, h, lev, &bw, NULL); bw_flush(&bw); if (bw.err) die("wav overflow"); n = bw.n; }
        double t1 = cpu(); memset(v, 0x33, 4 * w * h); BitR r = {.p = zb, .n = n};
        if (bp) planes_code(v, w, h, lev, zb, n, 1); else if (wav_code(v, w, h, lev, NULL, &r)) die("wav decode");
        wav2d(v, w, h, lev, f, 1); for (size_t i = 0; i < w * h; i++) if (v[i] != x[p * w * h + i]) die("wav mismatch");
        double t2 = cpu(); te += t1 - t0; td += t2 - t1; tot += n;
    }
    char m[32]; snprintf(m, sizeof m, "%u levels", lev); row(grp, wav_name[f], m, bp ? "bitplane AC" : "golomb+ctx", tot + HDR + 4 * (k - 1), te, td); free(v);
}
static void spec_row(const uint16_t *x, size_t w, size_t h, size_t Z, unsigned P, unsigned om, unsigned col, int ctx, const char *grp) {
    SpecCfg c = spec_default; c.bits = BT; c.P = P; c.omega = om; c.column = col; size_t b = w * h, tot = 0; uint32_t *u = xm(4 * b); int32_t *s = xm(4 * b); uint16_t *u16 = xm(2 * b); double te = 0, td = 0;
    RiceCfg rc = {BT, P_ZERO, M_BOUND, 1, 1, 0}; /* prediction 0 with the bounded map is the identity */
    memset(yb, 0, 2 * N);
    for (size_t z = 0; z < Z; z++) {
        double t0 = cpu(); if (spec_band((uint16_t *)(uintptr_t)x, w, h, z, &c, u, 0)) die("spec"); size_t n;
        if (ctx) { for (size_t i = 0; i < b; i++) s[i] = unzz(u[i]); BitW bw = {.p = zb, .cap = zc}; coef_code(s, w, 0, 0, w, h, &bw, NULL); bw_flush(&bw); if (bw.err) die("spec overflow"); n = bw.n; }
        else { for (size_t i = 0; i < b; i++) u16[i] = (uint16_t)u[i]; n = rice_encode(u16, b, &rc, zb, zc, NULL); if (!n) die("spec rice"); }
        double t1 = cpu(); memset(u, 0, 4 * b); BitR r = {.p = zb, .n = n};
        if (ctx) { if (coef_code(s, w, 0, 0, w, h, NULL, &r)) die("spec decode"); for (size_t i = 0; i < b; i++) u[i] = zz(s[i]); }
        else { if (rice_decode(zb, n, u16, b)) die("spec rice decode"); for (size_t i = 0; i < b; i++) u[i] = u16[i]; }
        if (spec_band(yb, w, h, z, &c, u, 1)) die("spec inverse"); double t2 = cpu(); te += t1 - t0; td += t2 - t1; tot += n;
    }
    if (memcmp(x, yb, 2 * N)) die("spec mismatch");
    char p[40]; snprintf(p, sizeof p, "interband P=%u O=%u%s", P, om, col ? " column" : ""); row(grp, p, "bounded", ctx ? "golomb+ctx" : "rice J=16", tot + HDR + 4 * (Z - 1), te, td); free(u); free(s); free(u16);
}
/* S5, the idea of CCSDS 122.1 + 122.0: 5-level 5/3 integer wavelet across the bands, then a 3-level integer 9/7 per band
   with our bit-plane coder. Lossless and decoded, but not the standard's bitstream. */
static void spectral(char **a) {
    size_t W = num(a[2]), H = num(a[3]), Z = num(a[4]), b = W * H; BT = (unsigned)num(a[5]); N = b * Z; if (!N || Z < 2 || Z > 512) die("shape");
    uint16_t *x = get_samples(a[1], N, BT); int32_t *v = xm(4 * N), l[512], t[512]; zc = 4 * b + 4096; zb = xm(zc);
    for (int lev = 0; lev <= 5; lev += 5) { size_t tot = 0, bad = 0; double t0 = cpu();
        for (size_t i = 0; i < b; i++) { for (size_t z = 0; z < Z; z++) l[z] = x[z * b + i]; size_t n = Z; for (int k = 0; k < lev && n > 1; k++, n = (n + 1) / 2) wav_fwd(l, n, W_53, t); for (size_t z = 0; z < Z; z++) v[z * b + i] = l[z]; }
        for (size_t z = 0; z < Z; z++) { int32_t *p = v + z * b; if (wav2d(p, W, H, 3, W_97M, 0)) die("wav"); size_t n = planes_code(p, W, H, 3, zb, zc, 0); memset(p, 0x33, 4 * b); planes_code(p, W, H, 3, zb, n, 1); if (wav2d(p, W, H, 3, W_97M, 1)) die("wav"); tot += n; }
        for (size_t i = 0; i < b; i++) { size_t len[6] = {Z}; int k = 0; for (; k < lev && len[k] > 1; k++) len[k + 1] = (len[k] + 1) / 2;
            for (size_t z = 0; z < Z; z++) l[z] = v[z * b + i];
            while (k--) wav_inv(l, len[k], W_53, t);
            for (size_t z = 0; z < Z; z++) bad += l[z] != x[z * b + i]; }
        if (bad) die("spectral mismatch");
        double s = cpu() - t0; printf("%s,%zu,%u,bands,%d spectral levels,9/7m 3 levels,bitplane AC,%zu,%.4f,%.2f\n", a[0], N, BT, lev, tot + HDR + 4 * (Z - 1), 8.0 * (double)tot / (double)N, s); }
}
static void bench(char **a) {
    nm = a[0]; size_t W = num(a[2]), H = num(a[3]), Z = num(a[4]); BT = (unsigned)num(a[5]); int mos = (int)num(a[6]); N = W * H * Z; if (!N || BT < 2 || BT > 16) die("shape");
    uint16_t *x = get_samples(a[1], N, BT); zc = 4 * N + 4096; zb = xm(zc); yb = xm(2 * N);
    row("none", "none", "none", "packed raw", (N * BT + 7) / 8 + HDR, 1, 1);
    size_t w = W, h = H, k = Z; const uint16_t *q = x; uint16_t *pl = xm(2 * N); const char *g = Z > 1 ? "bands" : "image";
    for (unsigned p = 0; p < P_COUNT; p++) { RiceCfg c = {BT, p, M_BOUND, 1, 1, W}; rice_row(x, &c, mos ? "interleaved" : g, 1); }
    if (mos) { /* mosaic: same-colour prediction without moving samples, then real separation */
        for (unsigned p = P_CHAN; p < P_COUNT; p++) { RiceCfg c = {BT, p, M_BOUND, 1, 2, 2 * W}; rice_row(x, &c, "interleaved same-colour ref", 1); }
        planes(x, W, H, pl); unplanes(pl, W, H, yb); if (memcmp(x, yb, 2 * N)) die("planes");
        q = pl; w = W / 2; h = H / 2; k = 4; g = "colour planes";
        for (unsigned p = 0; p < P_COUNT; p++) { RiceCfg c = {BT, p, M_BOUND, 1, 1, w}; rice_row(q, &c, g, 1); }
    }
    for (unsigned m = 0; m < 2; m++) { RiceCfg c = {BT, P_MED, m, 1, 1, w}; rice_row(q, &c, g, 1); }
    for (unsigned j = 0; j < 4; j++) if (j != 1) { RiceCfg c = {BT, P_MED, M_BOUND, j, 1, w}; rice_row(q, &c, g, 1); }
    if (BT <= 8) for (int p = 0; p < 2; p++) { double t0 = cpu(); size_t n = huff(q, N, w, p ? P_MED : P_PREV, zb, zc, yb); if (memcmp(q, yb, 2 * N)) die("huff mismatch"); double t = cpu() - t0; row(g, p ? "med" : "prev", "wrap", "huffman+128B table", n + HDR, t, t); }
    if (mos) loco_row(x, W, H, Z, 7, 1, "interleaved");
    for (unsigned f = 0; f < 8; f = 2 * f + 1) loco_row(q, w, h, k, f, 1, g);
    for (size_t s = 4; s <= 64 && s <= h; s *= 4) loco_row(q, w, h, k, 7, s, g);
    for (int f = 0; f < W_COUNT; f++) wav_row(q, w, h, k, f, 4, 0, g);
    wav_row(q, w, h, k, W_53, 4, 1, g); wav_row(q, w, h, k, W_97M, 4, 1, g); wav_row(q, w, h, k, W_B, 4, 1, g);
    static const unsigned Ps[] = {0, 1, 3, 8, 15}; for (int i = 0; i < 5; i++) if (!Ps[i] || Ps[i] < k + 4) { spec_row(q, w, h, k, Ps[i], 13, 0, 1, g); if (Z > 1) spec_row(q, w, h, k, Ps[i], 13, 1, 1, g); }
    spec_row(q, w, h, k, 3, 13, 0, 0, g); spec_row(q, w, h, k, 3, 19, 0, 1, g);
    free(x); free(pl); free(zb); free(yb);
}
int main(int ac, char **av) {
    const char *c = ac > 1 ? av[1] : "";
    if (!strcmp(c, "mastcam") && ac == 7) mastcam(av + 2);
    else if (!strcmp(c, "be16") && ac == 10) be16(av + 2);
    else if (!strcmp(c, "rebuild") && ac == 8) rebuild(av + 2);
    else if (!strcmp(c, "spectral") && ac == 8) spectral(av + 2);
    else if (!strcmp(c, "bench") && ac == 9) bench(av + 2);
    else if ((!strcmp(c, "pgm") || !strcmp(c, "planes")) && ac == 7) {
        size_t W = num(av[3]), H = num(av[4]); unsigned b = (unsigned)num(av[5]); uint16_t *x = get_samples(av[2], W * H, b);
        if (c[1] == 'l') { uint16_t *o = xm(2 * W * H); if (W % 2 || H % 2) die("odd mosaic"); planes(x, W, H, o); put_samples(av[6], o, W * H, b); }
        else { FILE *f = fopen(av[6], "wb"); if (!f) die("open"); fprintf(f, "P5\n%zu %zu\n%u\n", W, H, (1u << b) - 1); for (size_t i = 0; i < W * H; i++) { if (b > 8) putc(x[i] >> 8, f); putc(x[i] & 255, f); } if (fclose(f)) die("write"); }
    } else { fputs("usage: see space.c\n", stderr); return 2; }
    return 0;
}
