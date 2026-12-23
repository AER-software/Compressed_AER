/* Two SVG plots from raw rows (bench/bench.c). C17, POSIX.
   usage: plots REFDIR AERDIR TITLE OUT_PREFIX  -> OUT_PREFIX-size-time.svg and OUT_PREFIX-families.svg
   A codec found in both directories counts from AERDIR. */
#include <glob.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BASE "xz-lc4-d64m"
#define OURS "aerc-10"
typedef struct { char codec[48], file[128], fam[48]; double z, cpu, n, rss; } Row;
typedef struct { const char *codec; double z, cpu, lim, rss; } Sum;
static Row r[8192]; static int nr;
static void die(const char *s) { fprintf(stderr, "plots: %s\n", s); exit(1); }
static void load(const char *dir) {
    char p[1024], l[2048]; glob_t g; snprintf(p, sizeof p, "%s/*.csv", dir); if (glob(p, 0, NULL, &g)) die(dir);
    for (size_t i = 0; i < g.gl_pathc; i++) { FILE *f = fopen(g.gl_pathv[i], "r"); if (!f || !fgets(l, sizeof l, f)) die(g.gl_pathv[i]);
        while (fgets(l, sizeof l, f)) { char *c[18]; int k = 0; for (char *q = l; q && k < 18; k++) { c[k] = q; q = strchr(q, ','); if (q) *q++ = 0; }
            if (k < 18 || strcmp(c[16], "1")) die("bad or failed row"); /* codec,threads,file,project,family,split,bytes,compressed,enc_*4,dec_wall,dec_cpu,dec_rss,dec_exit,ok,load */
            int j = 0; while (j < nr && (strcmp(r[j].codec, c[0]) || strcmp(r[j].file, c[2]))) j++;
            if (j == 8192) die("too many rows"); if (j == nr) nr++;
            snprintf(r[j].codec, 48, "%s", c[0]); snprintf(r[j].file, 128, "%s", c[2]); snprintf(r[j].fam, 48, "%s", c[4]); r[j].n = atof(c[6]); r[j].z = atof(c[7]); r[j].cpu = atof(c[13]); r[j].rss = atof(c[14]); }
        fclose(f); }
    globfree(&g);
}
#define TXT(x, y, a, col, sz) "<text x=\"" x "\" y=\"" y "\" text-anchor=\"" a "\" fill=\"" col "\" font-size=\"" sz "\">"
#define INK "#191919"
#define MUT "#666666"
static FILE *svg(const char *pre, const char *suf, int w, int h) {
    char p[1024]; snprintf(p, sizeof p, "%s-%s.svg", pre, suf); FILE *f = fopen(p, "w"); if (!f) die(p);
    fprintf(f, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" font-family=\"sans-serif\">\n<rect width=\"100%%\" height=\"100%%\" fill=\"#ffffff\"/>\n", w, h); return f;
}
static void done(FILE *f) { fputs("</svg>\n", f); if (fclose(f)) die("write"); }
static void size_time(const char *title, const char *out) {
    static Sum s[128]; int n = 0; double lim = 0, lo = 1e9, hi = 0, zl = 1e18, zh = 0, zo = 0;
    for (int i = 0; i < nr; i++) { int k = 0; while (k < n && strcmp(s[k].codec, r[i].codec)) k++;
        if (k == 128) die("codecs"); if (k == n) s[n++].codec = r[i].codec;
        s[k].z += r[i].z; s[k].cpu += r[i].cpu; s[k].lim += 0.25 + 10 * r[i].n / (100 << 20); if (r[i].rss > s[k].rss) s[k].rss = r[i].rss; }
    for (int k = 0; k < n; k++) if (!strcmp(s[k].codec, OURS)) { lim = s[k].lim; zo = s[k].z; }
    if (!zo) die("no " OURS " rows");
    for (int k = 0; k < n; k++) { if (s[k].z > 1.8 * zo) s[k].z = 0; else { lo = fmin(lo, s[k].cpu); hi = fmax(hi, s[k].cpu); zl = fmin(zl, s[k].z); zh = fmax(zh, s[k].z); } }
    double x0 = log10(lo) - .15, x1 = log10(fmax(hi, lim)) + .15, y0 = floor(zl / 1e6), y1 = ceil(zh / 1e6);
#define X(v) (70 + 780 * (log10(v) - x0) / (x1 - x0))
#define Y(v) (430 - 340 * ((v) / 1e6 - y0) / (y1 - y0))
    FILE *f = svg(out, "size-time", 880, 490);
    fprintf(f, TXT("20", "26", "start", INK, "14") "%s: size against decode time</text>\n", title);
    const char *lab[] = {"aerc", "rival within the decode limits", "rival over the CPU or RAM limit", "aerc over the limit"}, *fill[] = {"#257de0", "#8a8a8a", "#ffffff", "#ffffff"}, *edge[] = {"#257de0", "#8a8a8a", "#8a8a8a", "#257de0"};
    for (int i = 0; i < 4; i++) fprintf(f, "<circle cx=\"%d\" cy=\"52\" r=\"5\" fill=\"%s\" stroke=\"%s\" stroke-width=\"1.5\"/><text x=\"%d\" y=\"56\" fill=\"" MUT "\" font-size=\"11\">%s</text>\n", 26 + i * 200, fill[i], edge[i], 36 + i * 200, lab[i]);
    for (double v = y0; v <= y1; v++) fprintf(f, "<path d=\"M70 %.1fH850\" stroke=\"#e7e7e7\"/><text x=\"62\" y=\"%.1f\" text-anchor=\"end\" fill=\"" MUT "\" font-size=\"11\">%.0f</text>\n", Y(v * 1e6), Y(v * 1e6) + 4, v);
    for (int e = -3; e < 6; e++) for (int m = 1; m < 6; m += m == 1 ? 1 : 3) { double v = m * pow(10, e); if (log10(v) >= x0 && log10(v) <= x1) fprintf(f, "<text x=\"%.1f\" y=\"448\" text-anchor=\"middle\" fill=\"" MUT "\" font-size=\"11\">%g</text>\n", X(v), v); }
    fprintf(f, "<path d=\"M%.1f 80V430\" stroke=\"" MUT "\" stroke-dasharray=\"4 3\"/><text x=\"%.1f\" y=\"78\" text-anchor=\"middle\" fill=\"" MUT "\" font-size=\"11\">decode CPU limit</text>\n", X(lim), X(lim));
    for (int k = 0; k < n; k++) if (s[k].z) { int ours = !strncmp(s[k].codec, "aerc", 4), ok = s[k].cpu <= lim && s[k].rss <= 256 << 20, i = ours ? ok ? 0 : 3 : ok ? 1 : 2;
        fprintf(f, "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"5\" fill=\"%s\" stroke=\"%s\" stroke-width=\"1.5\"><title>%s: %.0f bytes, %.2f s</title></circle>\n", X(s[k].cpu), Y(s[k].z), fill[i], edge[i], s[k].codec, s[k].z, s[k].cpu);
        static const char *const show[] = {"aerc-9", "aerc-10", "aerc-11", BASE, "zpaq-m5", "lpaq8-7", "kanzi-l8", "kanzi-lzp-tpaq", "bzip3-b48", "brotli-11", "zstd-19"};
        for (size_t j = 0; j < sizeof show / sizeof *show; j++) if (!strcmp(show[j], s[k].codec)) fprintf(f, "<text x=\"%.1f\" y=\"%.1f\" text-anchor=\"middle\" fill=\"%s\" font-size=\"11\">%s</text>\n", X(s[k].cpu), Y(s[k].z) + 18, ours ? INK : MUT, s[k].codec); }
    fprintf(f, "<text x=\"460\" y=\"474\" text-anchor=\"middle\" fill=\"" MUT "\" font-size=\"12\">decode CPU, seconds (log scale)</text><text x=\"20\" y=\"260\" text-anchor=\"middle\" fill=\"" MUT "\" font-size=\"12\" transform=\"rotate(-90 20 260)\">compressed size, MB (axis starts at %.0f)</text>\n", y0);
    done(f);
}
static void families(const char *title, const char *out) {
    typedef struct { const char *f; double a, b, d; } Fam; Fam t[64]; int n = 0; double lo = 0, hi = 0;
    for (int i = 0; i < nr; i++) { int a = !strcmp(r[i].codec, OURS), b = !strcmp(r[i].codec, BASE); if (!a && !b) continue;
        int k = 0; while (k < n && strcmp(t[k].f, r[i].fam)) k++;
        if (k == 64) die("families"); if (k == n) { t[n].f = r[i].fam; t[n].a = t[n].b = 0; n++; }
        if (a) t[k].a += r[i].z; else t[k].b += r[i].z; }
    for (int i = 0; i < n; i++) { if (!t[i].a || !t[i].b) die("a family lacks one codec"); t[i].d = 100 * (t[i].a / t[i].b - 1); for (int j = i; j && t[j].d < t[j - 1].d; j--) { Fam x = t[j]; t[j] = t[j - 1]; t[j - 1] = x; } }
    for (int i = 0; i < n; i++) { lo = fmin(lo, t[i].d); hi = fmax(hi, t[i].d); }
    double k = 600 / (hi - lo), z = 210 - lo * k; FILE *f = svg(out, "families", 880, 70 + 32 * n);
    fprintf(f, TXT("20", "26", "start", INK, "14") "%s: " OURS " bytes against " BASE ", by data family</text>\n", title);
    for (int i = 0; i < n; i++) { double y = 50 + 32 * i, w = fabs(t[i].d) * k, x = t[i].d < 0 ? z - w : z;
        fprintf(f, "<rect x=\"%.1f\" y=\"%.0f\" width=\"%.1f\" height=\"18\" fill=\"#257de0\"/><text x=\"150\" y=\"%.0f\" text-anchor=\"end\" fill=\"" MUT "\" font-size=\"12\">%s</text><text x=\"%.1f\" y=\"%.0f\" text-anchor=\"%s\" fill=\"" INK "\" font-size=\"12\">%+.1f%%</text>\n",
                x, y, w, y + 13, t[i].f, t[i].d < 0 ? x - 5 : x + w + 5, y + 13, t[i].d < 0 ? "end" : "start", t[i].d); }
    fprintf(f, "<path d=\"M%.1f 44V%d\" stroke=\"" MUT "\"/>\n", z, 50 + 32 * n); done(f);
}
int main(int ac, char **a) {
    if (ac != 5) { fputs("usage: plots REFDIR AERDIR TITLE OUT_PREFIX\n", stderr); return 2; }
    load(a[1]); load(a[2]); size_time(a[3], a[4]); families(a[3], a[4]); return 0;
}
