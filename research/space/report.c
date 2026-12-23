/* Tables of the spacecraft track from the raw rows. Test-only C17. Run in research/space.
   report gate TRAIN.csv VAL.csv > results/gate.csv        S6 selector; thresholds are picked on TRAIN only
   report select                                           S6 on images: one rule per family against every method
   report ledger > spacecraft-experiments.csv              results/ to the experiment ledger
   report manifest SCRATCH > data/manifest.csv             product labels, URLs and SHA-256 (runs shasum) */
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void die(const char *s) { fprintf(stderr, "report: %s\n", s); exit(1); }
static void *xr(void *p, size_t n) { p = realloc(p, n); if (!p) die("out of memory"); return p; }
static char *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) die(p);
    char *b = NULL; size_t c = 0, k = 0, g; do { b = xr(b, (c += 1 << 20) + 1); k += g = fread(b + k, 1, c - k, f); } while (g && k == c);
    if (ferror(f)) die("read");
    fclose(f); b[k] = 0; if (n) *n = k; return b;
}
enum { COLS = 16 };
typedef struct { char *c[COLS]; } Row;
typedef struct { Row *r; size_t n; } Csv;
static Csv rd(const char *p) { /* these files contain no quotes */
    Csv t = {0}; char *s = slurp(p, NULL);
    while (*s) { t.r = xr(t.r, (t.n + 1) * sizeof(Row)); Row *r = &t.r[t.n++]; int k = 0; char *e = s + strcspn(s, "\n"); int end = !*e; *e = 0;
        for (int i = 0; i < COLS; i++) r->c[i] = e;
        for (char *q = s;; q++) { if (k == COLS) die("too many columns"); r->c[k++] = q; q += strcspn(q, ","); if (!*q) break; *q = 0; }
        s = end ? e : e + 1; }
    return t;
}
static int eq(const char *a, const char *b) { return !strcmp(a, b); }
static void field(const char *s, char end) { /* CSV field, quoted when needed */
    if (s[strcspn(s, ",\"\n")]) { putchar('"'); for (; *s; s++) { if (*s == '"') putchar('"'); putchar(*s); } putchar('"'); } else fputs(s, stdout);
    putchar(end);
}
/* ---- gate ---- */
typedef struct { char *name; double f[2]; long z[2][7]; } File;
typedef struct { File *f; size_t n; } Set;
static Set files(const char *p) {
    Csv t = rd(p); Set s = {0};
    for (size_t i = 0; i < t.n; i++) { char **c = t.r[i].c; size_t j = 0; while (j < s.n && !eq(s.f[j].name, c[0])) j++;
        if (j == s.n) { s.f = xr(s.f, ++s.n * sizeof *s.f); s.f[j] = (File){.name = c[0], .f = {atof(c[2]), atof(c[3])}}; }
        int m = atoi(c[4]); if (m < 0 || m > 6) die("mode");
        s.f[j].z[0][m] = atol(c[5]); s.f[j].z[1][m] = atol(c[6]); }
    return s;
}
typedef struct { int kind, feat, m; double t; } Policy; /* kind 0 best, 1 fixed mode m, 2 threshold */
static int pick(const File *e, int be, Policy p) {
    if (p.kind == 1) return p.m;
    if (p.kind == 2) return e->f[p.feat] >= p.t ? p.m : 0;
    int b = 0; for (int m = 1; m < 7; m++) if (e->z[be][m] < e->z[be][b]) b = m;
    return b;
}
static long total(Set s, int be, Policy p) { long n = 0; for (size_t i = 0; i < s.n; i++) n += s.f[i].z[be][pick(&s.f[i], be, p)]; return n; }
static const char *dec4(double v) { static char b[4][32]; static int k; char *s = b[k++ & 3]; int n = snprintf(s, 32, "%.4f", v); while (s[n - 1] == '0' && s[n - 2] != '.') s[--n] = 0; return s; }
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static void gate(const char *a, const char *b) {
    Set s[2] = {files(a), files(b)}; const char *bn[] = {"zstd", "xz"}, *sn[] = {"train", "val"}, *fn[] = {"hit", "digit"};
    puts("backend,split,policy,bytes,vs_raw_pct,regret_bytes,regret_pct");
    for (int be = 0; be < 2; be++) {
        Policy g = {1, 0, 0, 0}, on = {1, 0, 1, 0}; long best = total(s[0], be, g);
        for (int f = 0; f < 2; f++) { double *t = xr(NULL, (s[0].n + 1) * sizeof *t); for (size_t i = 0; i < s[0].n; i++) t[i] = s[0].f[i].f[f];
            qsort(t, s[0].n, sizeof *t, cmpd);
            for (size_t i = 0; i < s[0].n; i++) for (int m = 1; m < 7; m++) { Policy p = {2, f, m, t[i]}; long z = total(s[0], be, p); if (z < best) { best = z; g = p; } }
            free(t); }
        for (int m = 2; m < 7; m++) if (total(s[0], be, (Policy){1, 0, m, 0}) < total(s[0], be, on)) on.m = m;
        char gn[64], of[32]; if (g.kind == 1) strcpy(gn, "raw always"); else snprintf(gn, sizeof gn, "gate %s>=%s: mode %d", fn[g.feat], dec4(g.t), g.m);
        snprintf(of, sizeof of, "forced on: mode %d", on.m);
        for (int k = 0; k < 2; k++) { Policy p[] = {{0}, {1, 0, 0, 0}, on, g}; const char *n[] = {"exhaustive", "forced off", of, gn}; long lo = total(s[k], be, p[0]), raw = total(s[k], be, p[1]);
            for (int i = 0; i < 4; i++) { long z = total(s[k], be, p[i]); printf("%s,%s,%s,%ld,%+.2f,%ld,%.2f\n", bn[be], sn[k], n[i], z, 100 * ((double)z / (double)raw - 1), z - lo, 100 * ((double)z / (double)lo - 1)); } }
        for (size_t i = 0; i < s[1].n; i++) { File *e = &s[1].f[i]; int o = pick(e, be, (Policy){0}), m = pick(e, be, g); long z = e->z[be][m];
            printf("%s,val-file,%s hit=%s digit=%s best=%d gate=%d,%ld,%+.2f,%ld,%.2f\n", bn[be], e->name, dec4(e->f[0]), dec4(e->f[1]), o, m, z, 100 * ((double)z / (double)e->z[be][0] - 1), z - e->z[be][o], 100 * ((double)z / (double)e->z[be][o] - 1)); }
    }
}
/* ---- image families ---- */
enum { MAST, MER8, MER12, CRISM, FAMS };
static int fam(const char *n) { return strstr(n, "_XXXX") ? MAST : !strncmp(n, "ms", 2) ? CRISM : !strncmp(n, "1n", 2) || !strncmp(n, "2p", 2) ? MER12 : MER8; }
static void selecting(void) {
    static const char *const fn[] = {"Mastcam 8b", "MER 8b", "MER 12b", "CRISM 12b"}; Csv t = rd("results/images-ours.csv"); long z[FAMS][4] = {{0}}; int ord[FAMS], no = 0;
    for (size_t i = 0; i < t.n;) { const char *n = t.r[i].c[0]; int f = fam(n); size_t j = i; long all = 0, med = 0, medrun = 0, ib = 0, col = 0;
        for (; j < t.n && eq(t.r[j].c[0], n); j++) { char **c = t.r[j].c; if (eq(c[3], "interleaved") || strstr(c[3], "ref") || eq(c[3], "none") || strstr(c[3], "strips")) continue;
            long b = atol(c[7]); if (!all || b < all) all = b;
            if (eq(c[4], "med") && eq(c[5], "wrap") && eq(c[6], "golomb+ctx+bias")) med = b;
            if (eq(c[4], "med") && eq(c[5], "wrap") && eq(c[6], "golomb+ctx+bias+run")) medrun = b;
            if (!strncmp(c[4], "interband", 9) && (!ib || b < ib)) ib = b;
            if (eq(c[4], "interband P=1 O=13 column")) col = b; }
        int k = 0; while (k < no && ord[k] != f) k++;
        if (k == no) ord[no++] = f;
        if (!med) med = medrun;
        if (f == CRISM && !col) die("no column row");
        z[f][0] += all; z[f][1] += med; z[f][2] += ib; z[f][3] += f == CRISM ? col : med; i = j; }
    puts("family,exhaustive_ours,forced MED (inter-band off),best inter-band per scene,fixed rule by family,rule regret %");
    for (int k = 0; k < no; k++) { long *v = z[ord[k]]; printf("%s,%ld,%ld,%ld,%ld,%.2f\n", fn[ord[k]], v[0], v[1], v[2], v[3], 100 * ((double)v[3] / (double)v[0] - 1)); }
}
/* ---- ledger ---- */
static Csv ours, cmx, fex; static int rows; static const char *pred = "not recorded in advance";
static const char *const fk[] = {"mastcam8", "mer8", "mer12", "crism12"}, *const grp[] = {"colour planes", "image", "image", "bands"};
static void add(const char *st, const char *h, const char *co, const char *ct, long a, long b, const char *v, const char *ver, const char *spd) {
    if (!a || !b) die(h);
    printf("E%03d,", ++rows); field(st, ','); field(h, ','); field(ct, ','); field(co, ',');
    printf("%s,%ld,%ld,%+.2f,%s,", pred, a, b, 100 * ((double)b / (double)a - 1), spd); field(ver, ','); field(v, '\n');
}
static const char *const dc = "decoded and compared";
/* key "group|pred|map|coder" with '@' for the family's own group; the last matching row counts */
static char **find(const char *n, const char *key, int f) {
    char k[160], r[256]; const char *at = strchr(key, '@'); char **hit = NULL;
    if (at) snprintf(k, sizeof k, "%.*s%s%s", (int)(at - key), key, grp[f], at + 1); else snprintf(k, sizeof k, "%s", key);
    for (size_t i = 0; i < ours.n; i++) { char **c = ours.r[i].c; if (!eq(c[0], n)) continue; snprintf(r, sizeof r, "%s|%s|%s|%s", c[3], c[4], c[5], c[6]); if (eq(r, k)) hit = c; }
    if (!hit) die(k);
    return hit;
}
#define EACH(i) for (size_t i = 0; i < ours.n; i++) if (!i || !eq(ours.r[i].c[0], ours.r[i - 1].c[0]))
static void img(const char *st, const char *h, const char *ka, const char *kb, unsigned fams, const char *const v[FAMS], int mixer) {
    for (int f = 0; f < FAMS; f++) if (fams >> f & 1) { long a = 0, b = 0, px = 0; double te = 0, td = 0; int n = 0; char co[32], sp[32] = "";
        EACH(i) { const char *nm = ours.r[i].c[0]; if (fam(nm) != f) continue;
            n++; a += atol(find(nm, ka, f)[7]);
            if (mixer) { for (size_t j = 0; j < cmx.n; j++) if (!strncmp(cmx.r[j].c[0], nm, strlen(nm)) && eq(cmx.r[j].c[2], kb)) b += atol(cmx.r[j].c[3]); }
            else { char **c = find(nm, kb, f); long N = atol(c[1]); b += atol(c[7]); px += N; te += (double)N / atof(c[9]); td += (double)N / atof(c[10]); } }
        if (!mixer) snprintf(sp, sizeof sp, "%.0f/%.0f", (double)px / te, (double)px / td);
        snprintf(co, sizeof co, "%s n=%d", fk[f], n); add(st, h, co, "sample-exact", a, b, v[f] ? v[f] : v[0], dc, sp); }
}
static void mix(const char *file, const char *m, const char *h, const char *v, const char *co, const char *ver) {
    Csv t = rd(file); long a = 0, b = 0, sz = 0; double te = 0, td = 0; int n = 0; char c[64], sp[40];
    for (size_t i = 0; i < t.n; i++) if (eq(t.r[i].c[2], m)) { char **r = t.r[i].c; n++; b += atol(r[3]); sz += atol(r[1]); double M = (double)atol(r[1]) / 1048576; te += M / atof(r[4]); if (*ver == 'd') td += M / atof(r[5]);
        for (size_t j = 0; j < t.n; j++) if (eq(t.r[j].c[0], r[0]) && eq(t.r[j].c[2], "0")) a += atol(t.r[j].c[3]); }
    if (!n) return;
    double M = (double)sz / 1048576; if (*ver == 'd') snprintf(sp, sizeof sp, "%.2f/%.2f", M / te, M / td); else snprintf(sp, sizeof sp, "%.2f/-", M / te);
    snprintf(c, sizeof c, "%s n=%d", co, n); add("S6/CM", h, c, "complete bytes", a, b, v, ver, sp);
}
static void ledger(void) {
    ours = rd("results/images-ours.csv"); cmx = rd("results/images-cm.csv"); fex = rd("results/fileexact.csv");
    enum { ALL = 15, M1 = 1 << MAST, C1 = 1 << CRISM };
#define V(...) (const char *const[FAMS]){__VA_ARGS__}
#define RB "|bounded|rice J=16"
#define MW "@|med|wrap|"
    puts("id,stage,hypothesis,contract,corpus,predicted_bytes,baseline_bytes,measured_bytes,delta_pct,candidate_enc/dec_MiB_per_cpu_s,correctness,decision");
    img("S1", "MED instead of previous sample", "@|prev" RB, "@|med" RB, ALL, V("keep"), 0);
    img("S1", "zigzag instead of bounded map", "@|med" RB, "@|med|zigzag|rice J=16", ALL, V("discard: bounded is never worse"), 0);
    img("S1", "block 64 instead of 16", "@|med" RB, "@|med|bounded|rice J=64", ALL, V("keep for size, not for loss containment"), 0);
    img("S2", "same-colour reference without moving samples", "interleaved|med" RB, "interleaved same-colour ref|med" RB, M1, V("keep"), 0);
    img("S2", "split colour planes vs same-colour reference", "interleaved same-colour ref|med" RB, "colour planes|med" RB, M1, V("discard as a transform: no gain over the reference"), 0);
    img("S3", "context selected k", MW "golomb", MW "golomb+ctx", ALL, V("keep only together with bias"), 0);
    img("S3", "bias correction", MW "golomb+ctx", MW "golomb+ctx+bias", ALL, V("keep"), 0);
    img("S3", "run mode", MW "golomb+ctx+bias", MW "golomb+ctx+bias+run", ALL, V("discard on natural images"), 0);
    img("S4", "5/3 wavelet + bit-plane coder vs LOCO", MW "golomb+ctx+bias", "@|5/3|4 levels|bitplane AC", ALL, V("discard: within 1% of LOCO but slower; much worse on crism12"), 0);
    img("S5", "three previous planes in adaptive prediction (P=3 vs P=0)", "@|interband P=0 O=13|bounded|golomb+ctx", "@|interband P=3 O=13|bounded|golomb+ctx", ALL,
        V("small gain", "no previous band: no-op", "no previous band: no-op", "discard P=3 neighbour sums"), 0);
    img("S5", "one previous band, column sums, vs LOCO", MW "golomb+ctx+bias", "bands|interband P=1 O=13 column|bounded|golomb+ctx", C1, V("keep for pushbroom spectral data"), 0);
    img("S5", "mixer with image contexts vs LOCO", MW "golomb+ctx+bias", "192", ALL, V("keep as contexts", "keep as contexts", "discard: worse than LOCO", "keep as contexts"), 1);
    for (int f = 0; f < FAMS; f++) { long a = 0, b = 0; int n = 0; char co[32]; for (size_t i = 1; i < fex.n; i++) if (fam(fex.r[i].c[0]) == f) { n++; a += atol(fex.r[i].c[3]); b += atol(fex.r[i].c[4]); }
        snprintf(co, sizeof co, "%s n=%d", fk[f], n); add("S1-S5", "header by xz + sample coder vs xz -9e on the whole file", co, "file-exact", a, b, "keep for recognised image files", "bytes summed from verified parts; no single container written", ""); }
    static const char *const scr[][3] = {{"1", "byte above", "keep"}, {"2", "column position", "keep"}, {"4", "field index", "keep if COL is too costly"}, {"8", "lane", "covered by COL"},
        {"16", "value in the same field, previous row", "keep: best single context"}, {"32", "row key", "keep"}, {"256", "control: order 5", "reference"}, {"512", "control: sparse", "reference"}, {"1024", "control: word bigram", "reference"}};
    for (int i = 0; i < 9; i++) mix("results/screen1.csv", scr[i][0], scr[i][1], scr[i][2], "train 256 KiB", "encode only");
    for (int i = 0; i < 2; i++) { const char *f = i ? "results/val8.csv" : "results/val1.csv", *c = i ? "val 8 MiB" : "val 1 MiB";
        mix(f, "2098", "frozen COL+DELTA+KEY+SELECT", "keep", c, dc); mix(f, "1792", "control: three extra generic contexts", "reference", c, dc); }
    mix("results/bins.csv", "192", "MED+RESID contexts on Mach-O binaries (stride 4, row 16)", "promising; tiny sample", "own binaries", dc);
    mix("results/bins.csv", "2098", "frozen text set on Mach-O binaries", "discard on binaries", "own binaries", dc);
    Csv tv = rd("results/transfer-val.csv"), it = rd("results/imagecoders-on-text.csv"), g = rd("results/gate.csv"), tr = rd("results/trial-val.csv");
    for (size_t i = 0; i < it.n;) { const char *n = it.r[i].c[0]; long lo = 0, x = 0; char h[160]; for (; i < it.n && eq(it.r[i].c[0], n); i++) { long b = atol(it.r[i].c[7]); if (!lo || b < lo) lo = b; }
        for (size_t j = 0; j < tv.n; j++) if (eq(tv.r[j].c[0], n) && eq(tv.r[j].c[4], "0")) x = atol(tv.r[j].c[6]);
        snprintf(h, sizeof h, "best image coder directly on text (%s) vs xz -9e", n); add("S1-S5", h, "val 1 MiB n=1", "complete bytes", x - 1, lo, "discard", dc, ""); }
    for (int be = 0; be < 2; be++) { const char *bn = be ? "xz" : "zstd"; long z[4] = {0}, t = 0; static const char *const pn[] = {"exhaustive", "forced on", "gate", "forced off"};
        for (size_t i = 0; i < g.n; i++) if (eq(g.r[i].c[0], bn) && eq(g.r[i].c[1], "val")) for (int k = 0; k < 4; k++) if (!strncmp(g.r[i].c[2], pn[k], strlen(pn[k]))) z[k] = atol(g.r[i].c[3]);
        for (size_t i = 0; i < tr.n; i++) for (size_t j = 0; j < tv.n; j++) if (eq(tv.r[j].c[0], tr.r[i].c[0]) && eq(tv.r[j].c[4], tr.r[i].c[1])) t += atol(tv.r[j].c[5 + be]);
        const char *const h[] = {"lanes: exhaustive choice of 7 modes", "lanes: forced on (mode 5)", "lanes: threshold on hit fraction", "lanes: 64 KiB trial with zstd -3"}, *const v[] = {"upper bound", "discard", "discard: does not transfer", "keep if an LZ backend is used"};
        for (int k = 0; k < 4; k++) { char b[96]; snprintf(b, sizeof b, "%s, backend %s", h[k], bn); add("S6", b, "val 1 MiB n=16", "complete bytes", z[3], k == 3 ? t : z[k], v[k], dc, ""); } }
    { /* S5 drift: its predictions were written down first, see results/drift-predictions.txt */
        pred = "results/drift-predictions.txt"; Csv d = rd("results/drift.csv"); static const char *const m[] = {"none", "swap", "drop", "shuffle"}, *const h[] = {"unchanged input", "one new field order per file", "1 field in 8 missing", "new field order on every line"};
        for (int k = 0; k < 4; k++) { long a = 0, b = 0; int n = 0; char c[64], t[96]; for (size_t i = 1; i < d.n; i++) if (eq(d.r[i].c[2], m[k])) { n++; a += atol(d.r[i].c[3]); b += atol(d.r[i].c[4]); }
            snprintf(c, sizeof c, "val logs 1 MiB n=%d", n); snprintf(t, sizeof t, "drift: frozen contexts, %s", h[k]); add("S5", t, c, "complete bytes", a, b, "keep: never worse than the base", dc, ""); } }
}
/* ---- manifest ---- */
static int ws(int c) { return c == ' ' || (c >= 9 && c <= 13); }
static int word(int c) { return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z') || c == '_'; }
/* first "NAME = value" in a label; anchored means at the start of a line, optionally behind "prefix:" */
static void label(const char *t, const char *name, int anchored, char out[128]) {
    size_t l = strlen(name); *out = 0;
    for (const char *p = t; (p = strstr(p, name)); p++) { const char *q = p + l, *b = p;
        while (ws(*q)) q++;
        if (*q++ != '=') continue;
        if (anchored) { if (b > t && b[-1] == ':') { b--; if (b == t || !word(b[-1])) continue; while (b > t && word(b[-1])) b--; }
            while (b > t && b[-1] != '\n' && ws(b[-1])) b--;
            if (b > t && b[-1] != '\n') continue; }
        while (ws(*q)) q++;
        if (*q == '"') q++;
        while (ws(*q) && *q != '\n') q++;
        size_t n = strcspn(q, "\"\n"); while (n && ws(q[n - 1])) n--;
        if (n > 127) die("label value"); memcpy(out, q, n); out[n] = 0; return; }
}
static void manifest(const char *S) {
    char p[1024]; snprintf(p, sizeof p, "%s/raw/shapes.csv", S); Csv sh = rd(p); snprintf(p, sizeof p, "%s/data/urls.txt", S); char *u = slurp(p, NULL); glob_t g = {0};
    snprintf(p, sizeof p, "%s/data/crism/*/*", S); if (glob(p, 0, NULL, &g)) die("no crism data");
    snprintf(p, sizeof p, "%s/data/m*/*/*", S); if (glob(p, GLOB_APPEND, NULL, &g)) die("no data");
    puts("product_id,file,url,bytes,sha256,instrument,group,sequence,samples,lines,bands,stored_bits,byte_order,flight_mode,provenance");
    for (size_t i = 0; i < g.gl_pathc; i++) { const char *f = g.gl_pathv[i], *b = strrchr(f, '/') + 1, *dot = strrchr(b, '.'); if (!dot) continue;
        char kind[32] = "", url[512] = "", key[256]; snprintf(key, sizeof key, "/%s", b);
        for (char *l = u; *l;) { char k[32], v[512]; int n = 0; if (sscanf(l, "%31s %511s%n", k, v, &n) != 2) break; size_t e = strlen(v); if (e > strlen(key) && eq(v + e - strlen(key), key)) { strcpy(kind, k); strcpy(url, v); } l += n; while (ws(*l)) l++; }
        if (!*url) die(b);
        int st = (int)(dot - b); char **s = NULL; for (size_t j = 0; j < sh.n; j++) if ((int)strlen(sh.r[j].c[0]) == st && !strncmp(sh.r[j].c[0], b, (size_t)st)) s = sh.r[j].c;
        if (!s) die("no shape");
        size_t n, ln; char *d = slurp(f, &n), *t = d, sha[65] = ""; ln = n;
        if (eq(dot, ".DAT") || (eq(kind, "crism") && eq(dot, ".img"))) { snprintf(p, sizeof p, "%.*s.%s", (int)(dot - f), f, eq(dot, ".DAT") ? "LBL" : "lbl"); t = slurp(p, &ln); }
        if (ln > 60000) ln = 60000;
        char *lb = xr(NULL, ln + 1); for (size_t j = 0; j < ln; j++) lb[j] = t[j] == '\r' ? '\n' : t[j] ? t[j] : 1; lb[ln] = 0;
        if (strchr(f, '\'')) die("quote in path");
        snprintf(p, sizeof p, "shasum -a 256 '%s'", f); FILE *q = popen(p, "r"); if (!q || fscanf(q, "%64s", sha) != 1 || pclose(q)) die("shasum");
        char id[128], day[128], ob[128], tm[128], sq[128], mode[128], gr[160]; label(lb, "PRODUCT_ID", 1, id); label(lb, "PLANET_DAY_NUMBER", 1, day); label(lb, "OBSERVATION_ID", 1, ob); label(lb, "START_TIME", 1, tm); label(lb, "SEQUENCE_ID", 1, sq);
        if (!*id) snprintf(id, sizeof id, "%.*s", st, b);
        if (*day) snprintf(gr, sizeof gr, "sol %s", day); else snprintf(gr, sizeof gr, "%s", *ob ? ob : (tm[10] = 0, tm));
        const char *par = strstr(lb, "= IMAGE_PARMS"); label(par ? par : lb, "INST_CMPRS_NAME", 0, mode); if (!*mode) label(lb, "COMPRESSION_TYPE", 1, mode);
        if (!*mode) label(lb, "INST_CMPRS_MODE", 1, mode);
        field(id, ','); field(b, ','); field(url, ','); printf("%zu,%s,%s,", n, sha, kind); field(gr, ','); field(sq, ','); printf("%s,%s,%s,%s,%s,", s[1], s[2], s[3], s[4], eq(kind, "mastcam") ? "bytes" : "big"); field(mode, ',');
        field(eq(kind, "mastcam") ? "losslessly returned; 8-bit companded before compression" : eq(kind, "mer") ? "returned as labelled; 8-bit products are table-companded from 12-bit" : "label: uncompressed samples", '\n');
        if (t != d) free(t);
        free(d); free(lb); }
    globfree(&g);
}
int main(int ac, char **a) {
    const char *c = ac > 1 ? a[1] : "";
    if (eq(c, "gate") && ac == 4) gate(a[2], a[3]); else if (eq(c, "select") && ac == 2) selecting(); else if (eq(c, "ledger") && ac == 2) ledger(); else if (eq(c, "manifest") && ac == 3) manifest(a[2]);
    else { fputs("usage: see report.c\n", stderr); return 2; }
    return fflush(stdout) || ferror(stdout);
}
