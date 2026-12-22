/* Aggregate bench.c CSV files. C17.
   usage: agg [-b BASE] [-c CODEC]... [-s SEED] [-n RESAMPLES] RAW.csv...
   Prints per split: codec totals, ratio, bits/byte, CPU, peak RSS and archive-budget eligibility (bench/PROTOCOL.md),
   sorted by compressed bytes; then per-family totals of the ten smallest codecs. With -b, each -c codec is compared to
   BASE: total change, median and worst per-file change, and a paired project-cluster bootstrap 95% interval. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAXR = 40000, NAME = 96, MAXG = 512 };
struct row { char codec[NAME], file[NAME], proj[NAME], fam[NAME], split[NAME]; double n, c, ec, dc, er, dr; int ok; };
struct tot { const char *codec; double n, c, ec, dc, eb, db, er, dr; int files, bad; char why[160]; };
static struct row *R; static size_t nr;
static double med[MAXR];
static uint64_t seed = 20261222;

static void die(const char *m) { fprintf(stderr, "agg: %s\n", m); exit(2); }
static uint64_t rnd(void) { /* splitmix64 */
    uint64_t z = (seed += UINT64_C(0x9E3779B97F4A7C15));
    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9); z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}
static int dcmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static int tcmp(const void *a, const void *b) {
    const struct tot *x = a, *y = b;
    if (!x->bad != !y->bad) return x->bad ? 1 : -1;
    return dcmp(&x->c, &y->c);
}
static void copy(char *d, const char *s) { if (strlen(s) >= NAME) die("name too long"); strcpy(d, s); }
static void load(const char *p) {
    char l[4096]; FILE *f = fopen(p, "r");
    if (!f || !fgets(l, sizeof l, f)) die(p);
    while (fgets(l, sizeof l, f)) {
        char *v[18], *s = l; int k = 0;
        for (; k < 18 && s; k++) { v[k] = s; s = strchr(s, ','); if (s) *s++ = 0; }
        if (k != 18 || s) die("bad row");
        if (nr == MAXR) die("too many rows");
        struct row *r = &R[nr++];
        copy(r->codec, v[0]); copy(r->file, v[2]); copy(r->proj, v[3]); copy(r->fam, v[4]); copy(r->split, v[5]);
        r->n = atof(v[6]); r->c = atof(v[7]); r->ec = atof(v[9]); r->er = atof(v[10]);
        r->dc = atof(v[13]); r->dr = atof(v[14]); r->ok = atoi(v[16]);
    }
    fclose(f);
}
static double total(const char *split, const char *codec, const char *fam, int *files) {
    double c = 0; *files = 0;
    for (size_t i = 0; i < nr; i++)
        if (R[i].ok && !strcmp(R[i].split, split) && !strcmp(R[i].codec, codec) && (!fam || !strcmp(R[i].fam, fam))) { c += R[i].c; ++*files; }
    return c;
}
static const struct row *find(const char *split, const char *codec, const char *file) {
    for (size_t i = 0; i < nr; i++)
        if (R[i].ok && !strcmp(R[i].split, split) && !strcmp(R[i].codec, codec) && !strcmp(R[i].file, file)) return &R[i];
    return NULL;
}
static void paired(const char *split, const char *base, const char *codec, long rs) {
    const char *proj[MAXG], *wf = ""; double b[MAXG] = {0}, c[MAXG] = {0}, sb = 0, sc = 0, worst = -1e9;
    size_t g = 0, m = 0, miss = 0;
    for (size_t i = 0; i < nr; i++) {
        if (strcmp(R[i].split, split) || strcmp(R[i].codec, base)) continue;
        const struct row *q = R[i].ok ? find(split, codec, R[i].file) : NULL;
        if (!q) { miss++; continue; }
        size_t j = 0; while (j < g && strcmp(proj[j], R[i].proj)) j++;
        if (j == g) { if (g == MAXG) die("too many projects"); proj[g++] = R[i].proj; }
        b[j] += R[i].c; c[j] += q->c; sb += R[i].c; sc += q->c;
        double d = 100 * (q->c / R[i].c - 1); med[m++] = d;
        if (d > worst) { worst = d; wf = R[i].file; }
    }
    if (!m) return;
    qsort(med, m, sizeof *med, dcmp);
    double median = m % 2 ? med[m / 2] : (med[m / 2 - 1] + med[m / 2]) / 2;
    double *bs = malloc((size_t)rs * sizeof *bs); if (!bs) die("memory");
    uint64_t s0 = seed; /* restored below: every comparison uses the same resamples */
    for (long r = 0; r < rs; r++) {
        double x = 0, y = 0;
        for (size_t j = 0; j < g; j++) { size_t k = (size_t)(rnd() % g); x += b[k]; y += c[k]; }
        bs[r] = 100 * (y / x - 1);
    }
    qsort(bs, (size_t)rs, sizeof *bs, dcmp);
    printf("| %s | %s | %s | %+.3f%% | %+.3f%% | %+.3f%% (%s) | [%+.3f%%, %+.3f%%] | %zu/%zu | %zu | %ld, %llu |\n", split, codec, base,
           100 * (sc / sb - 1), median, worst, wf, bs[(long)(0.025 * (double)rs)], bs[(long)(0.975 * (double)rs)], m, g, miss, rs, (unsigned long long)s0);
    seed = s0;
    free(bs);
}
static void why(struct tot *t) {
    char *w = t->why; size_t z = sizeof t->why; const double M = 1048576;
    if (t->bad) snprintf(w, z, "NO: %d failed", t->bad);
    else {
        int k = 0;
        if (t->ec > t->eb) k += snprintf(w + k, z - (size_t)k, " enc CPU %.0f%%", 100 * t->ec / t->eb);
        if (t->dc > t->db) k += snprintf(w + k, z - (size_t)k, " dec CPU %.0f%%", 100 * t->dc / t->db);
        if (t->er > 1024 * M) k += snprintf(w + k, z - (size_t)k, " enc RAM");
        if (t->dr > 256 * M) k += snprintf(w + k, z - (size_t)k, " dec RAM");
        if (k) { memmove(w + 3, w, (size_t)k + 1); memcpy(w, "NO:", 3); }
        else snprintf(w, z, "%s", t->ec > .9 * t->eb || t->dc > .9 * t->db ? "yes (borderline CPU)" : "yes");
    }
}
int main(int argc, char **argv) {
    const char *base = NULL, *cand[64]; int nc = 0, a = 1; long rs = 10000;
    if (!(R = malloc(MAXR * sizeof *R))) die("memory");
    for (; a + 1 < argc && argv[a][0] == '-'; a += 2) {
        if (argv[a][1] == 'b') base = argv[a + 1];
        else if (argv[a][1] == 'c' && nc < 64) cand[nc++] = argv[a + 1];
        else if (argv[a][1] == 's') seed = strtoull(argv[a + 1], NULL, 10);
        else if (argv[a][1] == 'n') rs = atol(argv[a + 1]);
        else die("bad option");
    }
    if (a >= argc || rs < 100) die("usage: agg [-b BASE] [-c CODEC]... [-s SEED] [-n RESAMPLES] RAW.csv...");
    for (; a < argc; a++) load(argv[a]);
    const char *sp[32]; int ns = 0;
    for (size_t i = 0; i < nr; i++) { int j = 0; while (j < ns && strcmp(sp[j], R[i].split)) j++; if (j == ns) { if (ns == 32) die("too many splits"); sp[ns++] = R[i].split; } }
    for (int s = 0; s < ns; s++) {
        static struct tot t[MAXG]; int nt = 0; memset(t, 0, sizeof t);
        const char *fam[64]; int nf = 0;
        for (size_t i = 0; i < nr; i++) {
            if (strcmp(R[i].split, sp[s])) continue;
            int j = 0; while (j < nt && strcmp(t[j].codec, R[i].codec)) j++;
            if (j == nt) { if (nt == MAXG) die("too many codecs"); t[nt++].codec = R[i].codec; }
            struct tot *u = &t[j]; u->files++;
            if (!R[i].ok) u->bad++;
            u->n += R[i].n; u->c += R[i].c > 0 ? R[i].c : 0; u->ec += R[i].ec; u->dc += R[i].dc;
            u->eb += .25 + 120 * R[i].n / 104857600; u->db += .25 + 10 * R[i].n / 104857600;
            if (R[i].er > u->er) u->er = R[i].er;
            if (R[i].dr > u->dr) u->dr = R[i].dr;
            j = 0; while (j < nf && strcmp(fam[j], R[i].fam)) j++;
            if (j == nf) { if (nf == 64) die("too many families"); fam[nf++] = R[i].fam; }
        }
        qsort(t, (size_t)nt, sizeof *t, tcmp);
        printf("\n### %s\n\n| codec | files | bytes | compressed | factor | bits/byte | enc CPU s | dec CPU s | enc RSS MiB | dec RSS MiB | archive-eligible |\n|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|---|\n", sp[s]);
        for (int j = 0; j < nt; j++) {
            struct tot *u = &t[j]; why(u);
            printf("| %s | %d | %.0f | %.0f | %.3f | %.4f | %.2f | %.2f | %.0f | %.0f | %s |\n", u->codec, u->files, u->n, u->c, u->c > 0 ? u->n / u->c : 0,
                   8 * u->c / u->n, u->ec, u->dc, u->er / 1048576, u->dr / 1048576, u->why);
        }
        for (int j = 0; j < nt; j++) if (!strncmp(t[j].why, "yes", 3)) { printf("\nBest eligible: **%s** (%.0f). ", t[j].codec, t[j].c); break; }
        if (nt && !t[0].bad) printf("Best measured, any budget: **%s** (%.0f).\n", t[0].codec, t[0].c);
        printf("\n| family | %s", "bytes"); int top = 0;
        for (; top < nt && top < 10 && !t[top].bad; top++) printf(" | %s", t[top].codec);
        printf(" |\n|---|--:"); for (int j = 0; j < top; j++) printf("|--:"); puts("|");
        for (int f = 0; f < nf; f++) {
            double n = 0; int k; for (size_t i = 0; top && i < nr; i++) if (!strcmp(R[i].split, sp[s]) && !strcmp(R[i].fam, fam[f]) && !strcmp(R[i].codec, t[0].codec)) n += R[i].n;
            printf("| %s | %.0f", fam[f], n);
            for (int j = 0; j < top; j++) printf(" | %.0f", total(sp[s], t[j].codec, fam[f], &k));
            puts(" |");
        }
    }
    if (base && nc) {
        puts("\n### Paired comparison (negative = smaller than base)\n\n| split | codec | base | total | median file | worst file | bootstrap 95% | files/projects | missing | resamples, seed |\n|---|---|---|--:|--:|---|---|--:|--:|---|");
        for (int s = 0; s < ns; s++) for (int c = 0; c < nc; c++) paired(sp[s], base, cand[c], rs);
    }
    return 0;
}
