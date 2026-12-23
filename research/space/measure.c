/* Section 8.3 resource figures for one scene and one method. Test-only C17, every decode is compared.
   measure NAME RAW W H BANDS BITS MOSAIC METHOD    METHOD: loco1 loco16 rice wavelet interband
   CSV: name,bits,method,segments,bytes,enc_cyc/sample,dec_cyc/sample,first_block_us,first_block_samples,
        seek_bytes,seek_samples,peak_rss_KiB
   Medians of 5. first_block: the first 16 rows (loco), the first band (interband), otherwise the whole
   plane or stream. seek: worst case of coded bytes read and samples decoded to reach one sample.
   Cycles come from the kernel's per-process counter on macOS (0 elsewhere). */
#define main space_main
#include "space.c"
#undef main
#include <sys/resource.h>
#ifdef __APPLE__
#include <libproc.h>
#include <unistd.h>
static double cyc(void) { struct rusage_info_v4 r; return proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r) ? 0 : (double)r.ri_cycles; }
#else
static double cyc(void) { return 0; }
#endif
enum { REP = 5 };
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static double med(double *v) { qsort(v, REP, sizeof *v, cmpd); return v[REP / 2]; }
static uint32_t *U; static int32_t *V;
/* codes segment data into zb+at, returns its size; dec != 0 decodes it into yb */
static size_t seg(int m, const uint16_t *x, size_t w, size_t h, size_t off, size_t b, size_t z, size_t at, size_t len, int dec) {
    BitW bw = {.p = zb + at, .cap = zc - at}; BitR br = {.p = zb + at, .n = len}; SpecCfg c = spec_default; c.bits = BT; c.P = 1; c.omega = 13; c.column = 1;
    if (m == 0) { if (loco_code(dec ? yb + off : (uint16_t *)(uintptr_t)(x + off), w, h, BT, 3, dec ? NULL : &bw, dec ? &br : NULL)) die("loco"); }
    else if (m == 1) { RiceCfg r = {BT, P_MED, M_BOUND, 1, 1, w}; if (dec) { if (rice_decode(zb + at, len, yb + off, b)) die("rice"); return len; }
        size_t n = rice_encode(x + off, b, &r, zb + at, zc - at, NULL); if (!n) die("rice"); return n; }
    else if (m == 2) {
        if (!dec) { for (size_t i = 0; i < b; i++) V[i] = x[off + i]; if (wav2d(V, w, h, 4, W_53, 0)) die("wav"); return planes_code(V, w, h, 4, zb + at, zc - at, 0); }
        planes_code(V, w, h, 4, zb + at, len, 1); wav2d(V, w, h, 4, W_53, 1); for (size_t i = 0; i < b; i++) yb[off + i] = (uint16_t)V[i]; return len; }
    else if (!dec) { if (spec_band((uint16_t *)(uintptr_t)x, w, h, z, &c, U, 0)) die("spec"); for (size_t i = 0; i < b; i++) V[i] = unzz(U[i]); coef_code(V, w, 0, 0, w, h, &bw, NULL); }
    else { if (coef_code(V, w, 0, 0, w, h, NULL, &br)) die("spec"); for (size_t i = 0; i < b; i++) U[i] = zz(V[i]); if (spec_band(yb, w, h, z, &c, U, 1)) die("spec"); }
    if (dec) return len;
    bw_flush(&bw); if (bw.err) die("overflow"); return bw.n;
}
int main(int ac, char **a) {
    static const char *const mn[] = {"loco1", "loco16", "rice", "wavelet", "interband"};
    if (ac != 9) { fputs("usage: see measure.c\n", stderr); return 2; }
    int sel = -1; for (int i = 0; i < 5; i++) if (!strcmp(a[8], mn[i])) sel = i;
    if (sel < 0) die("method");
    size_t w = num(a[3]), h = num(a[4]), k = num(a[5]); BT = (unsigned)num(a[6]); int mos = (int)num(a[7]); N = w * h * k; if (!N || BT < 2 || BT > 16) die("shape");
    uint16_t *x = get_samples(a[2], N, BT); if (mos) { uint16_t *p = xm(2 * N); planes(x, w, h, p); free(x); x = p; w /= 2; h /= 2; k = 4; }
    size_t s = sel == 1 ? 16 : 1, sh = (h + s - 1) / s, cnt = 0, b = w * h; int m = sel < 2 ? 0 : sel - 1;
    zc = 4 * N + 4096; zb = xm(zc); yb = xm(2 * N); U = xm(4 * b); V = xm(4 * b);
    size_t *at = xm((k * s + 1) * sizeof *at), mx = 0; double ce[REP], cd[REP], fb[REP]; size_t fs = 0;
    for (int r = 0; r < REP; r++) {
        double c0 = cyc(); cnt = 0;
        for (size_t p = 0; p < k; p++) for (size_t y = 0; y < h; y += sh) { size_t rows = h - y < sh ? h - y : sh; at[cnt + 1] = at[cnt] + seg(m, x, w, rows, p * b + y * w, rows * w, p, at[cnt], 0, 0); cnt++; }
        double c1 = cyc(); memset(yb, 0, 2 * N); double c2 = cyc(); cnt = 0;
        for (size_t p = 0; p < k; p++) for (size_t y = 0; y < h; y += sh) { size_t rows = h - y < sh ? h - y : sh; seg(m, x, w, rows, p * b + y * w, rows * w, p, at[cnt], at[cnt + 1] - at[cnt], 1); cnt++; }
        double c3 = cyc(); if (memcmp(x, yb, 2 * N)) die("mismatch");
        ce[r] = (c1 - c0) / (double)N; cd[r] = (c3 - c2) / (double)N;
        size_t rows = m == 0 && sh > 16 ? 16 : sh; fs = rows * w; memset(yb, 0, 2 * N); struct timespec t0, t1; timespec_get(&t0, TIME_UTC); seg(m, x, w, rows, 0, fs, 0, 0, at[1], 1); timespec_get(&t1, TIME_UTC);
        fb[r] = (double)(t1.tv_sec - t0.tv_sec) * 1e6 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e3; if (memcmp(x, yb, 2 * fs)) die("first block mismatch");
    }
    for (size_t i = 0; i < cnt; i++) if (at[i + 1] - at[i] > mx) mx = at[i + 1] - at[i];
    struct rusage ru; getrusage(RUSAGE_SELF, &ru); long rss = ru.ru_maxrss;
#ifdef __APPLE__
    rss /= 1024;
#endif
    /* with inter-band prediction the last band needs every band before it */
    size_t sb = m == 3 ? at[cnt] : mx, ss = m == 3 ? N : sh * w;
    printf("%s,%u,%s,%zu,%zu,%.1f,%.1f,%.0f,%zu,%zu,%zu,%ld\n", a[1], BT, mn[sel], cnt, at[cnt] + HDR + 4 * (cnt - 1), med(ce), med(cd), med(fb), fs, sb, ss, rss);
    free(x); free(zb); free(yb); free(U); free(V); free(at); return 0;
}
