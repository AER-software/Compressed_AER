/* Reads an xctrace time-profile export and counts leaf PC samples. Test-only C17, macOS (runs atos and llvm-objdump).
   pcs lines TRACE.xml BINARY            by innermost source line, then the addresses that have none
   pcs hot TRACE.xml BINARY N [SOURCE]   the N hottest instructions with the three before each, then the lines of
                                         run() and code_byte() in SOURCE (default src/entropy/cm.c) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void die(const char *s) { fprintf(stderr, "pcs: %s\n", s); exit(1); }
static void *xr(void *p, size_t n) { p = realloc(p, n); if (!p) die("out of memory"); return p; }
static char *all(FILE *f) { if (!f) die("cannot read"); char *b = NULL; size_t c = 0, k = 0, g; do { b = xr(b, (c += 1 << 20) + 1); k += g = fread(b + k, 1, c - k, f); } while (g); b[k] = 0; return b; }
static char *run(const char *cmd) { FILE *p = popen(cmd, "r"); char *b = all(p); if (pclose(p)) die(cmd); return b; }
typedef struct { char *key; uint64_t a; long n; } Cnt;
typedef struct { Cnt *v; size_t n; } Tab;
static void bump(Tab *t, const char *key, size_t kl, uint64_t a, long n) {
    for (size_t i = 0; i < t->n; i++) if (key ? strlen(t->v[i].key) == kl && !strncmp(t->v[i].key, key, kl) : t->v[i].a == a) { t->v[i].n += n; return; }
    t->v = xr(t->v, (t->n + 1) * sizeof *t->v); char *k = NULL; if (key) { k = xr(NULL, kl + 1); memcpy(k, key, kl); k[kl] = 0; }
    t->v[t->n++] = (Cnt){k, a, n};
}
static void by_count(Tab *t) { for (size_t i = 1; i < t->n; i++) { Cnt c = t->v[i]; size_t j = i; for (; j && t->v[j - 1].n < c.n; j--) t->v[j] = t->v[j - 1]; t->v[j] = c; } }
static uint64_t *slot(uint64_t **v, size_t *n, unsigned long id) { if (id > 1u << 26) die("id"); if (id >= *n) { size_t m = 2 * id + 64; *v = xr(*v, m * sizeof **v); memset(*v + *n, 0, (m - *n) * sizeof **v); *n = m; } return &(*v)[id]; }
/* attribute value inside the tag that starts at p */
static const char *attr(const char *p, const char *name) { const char *e = p + strcspn(p, ">"), *q = strstr(p, name); return q && q < e ? q + strlen(name) : NULL; }
static uint64_t load_addr; static long total;
static Tab samples(const char *x, const char *bin, int hot) {
    uint64_t *fr = NULL, *bt = NULL; size_t nf = 0, nb = 0; Tab t = {0}; char name[256]; const char *q, *s = strrchr(bin, '/');
    for (const char *p = x; (p = strstr(p, "<frame id=\"")); p++) if ((q = attr(p, "addr=\""))) *slot(&fr, &nf, strtoul(p + 11, NULL, 10)) = strtoull(q, NULL, 16);
    snprintf(name, sizeof name, " name=\"%s\"", s ? s + 1 : bin);
    for (const char *p = x; !load_addr && (p = strstr(p, "<binary id=\"")); p++) if (attr(p, name) && (q = attr(p, "load-addr=\""))) load_addr = strtoull(q, NULL, 16);
    if (!load_addr) die("binary not in the trace");
    for (const char *p = x, *e; (p = strstr(p, "<row>")) && (e = strstr(p, "</row>")); p = e) { const char *d = p, *f = NULL; uint64_t id = 0;
        for (; (d = strstr(d, "backtrace id=\"")) && d < e; d++) if (d[-1] == '<' || !strncmp(d - 8, "<tagged-", 8)) break;
        if (d && d < e) { for (f = d; (f = strstr(f, "<frame ")) && f < e; f++) if (!strncmp(f + 7, "id=\"", 4) || !strncmp(f + 7, "ref=\"", 5)) break; if (f && f >= e) f = NULL; }
        if (f) { id = strtoul(strchr(f, '"') + 1, NULL, 10); *slot(&bt, &nb, strtoul(d + 14, NULL, 10)) = id + 1; }
        else { d = strstr(p, "backtrace ref=\""); if (!d || d > e) continue; id = *slot(&bt, &nb, strtoul(d + 15, NULL, 10)); if (!id--) continue; }
        uint64_t a = *slot(&fr, &nf, id); if (a) { bump(&t, NULL, 0, hot ? (a - load_addr + 0x100000000u) & ~(uint64_t)3 : a, 1); total++; } }
    free(fr); free(bt); if (!total) die("no samples"); return t;
}
static char **atos(const Tab *t, const char *bin, int hot) { /* one block of lines per address */
    char *c = xr(NULL, 1024 + strlen(bin) + 24 * t->n), **b = xr(NULL, (t->n + 1) * sizeof *b); int k = sprintf(c, "atos -i -o '%s'", bin); size_t n = 0;
    if (!hot) k += sprintf(c + k, " -l 0x%llx", (unsigned long long)load_addr);
    for (size_t i = 0; i < t->n; i++) k += sprintf(c + k, " 0x%llx", (unsigned long long)t->v[i].a);
    char *o = run(c); for (size_t l = strlen(o); l && o[l - 1] == '\n';) o[--l] = 0;
    for (char *p = o; p; ) { if (n == t->n) die("atos blocks"); b[n++] = p; p = strstr(p, "\n\n"); if (p) { *p = 0; p += 2; } }
    if (n != t->n) die("atos blocks");
    free(c); return b;
}
static const char *where(const char *l, size_t n, size_t *len) { /* the last "(file:line)" that ends the line */
    if (!n || l[n - 1] != ')') return NULL;
    size_t i = n - 1, d = 0; while (i && l[i - 1] >= '0' && l[i - 1] <= '9') { i--; d++; }
    if (!d || !i || l[i - 1] != ':') return NULL;
    while (i && l[i - 1] != '(' && l[i - 1] != ' ') i--;
    if (!i || l[i - 1] != '(') return NULL;
    *len = n - 1 - i; return l + i;
}
static void lines(Tab c, const char *bin) {
    char **b = atos(&c, bin, 0); Tab l = {0}, z = {0};
    for (size_t i = 0; i < c.n; i++) { size_t n = strcspn(b[i], "\n"), k = n; const char *w = where(b[i], n, &k); bump(&l, w ? w : b[i], k, 0, c.v[i].n);
        if (n > 2 && !strncmp(b[i] + n - 3, ":0)", 3)) bump(&z, NULL, 0, c.v[i].a - load_addr + 0x100000000u, c.v[i].n); }
    by_count(&l); by_count(&z); printf("%ld samples\n", total);
    for (size_t i = 0; i < l.n && i < 45; i++) printf("%5.1f%% %s\n", 100 * (double)l.v[i].n / (double)total, l.v[i].key);
    printf("no-line addresses: ["); for (size_t i = 0; i < z.n && i < 25; i++) printf("%s('0x%llx', %ld)", i ? ", " : "", (unsigned long long)z.v[i].a, z.v[i].n);
    puts("]");
}
typedef struct { uint64_t a; char *s; } Ins;
static int cmpi(const void *a, const void *b) { size_t x = *(const size_t *)a, y = *(const size_t *)b; return (x > y) - (x < y); }
static void hot(Tab c, const char *bin, size_t top, const char *src) {
    char cmd[1200]; snprintf(cmd, sizeof cmd, "xcrun llvm-objdump -d --no-show-raw-insn '%s'", bin); Ins *d = NULL; size_t n = 0, m = 0; char *o = run(cmd);
    for (char *l = o, *e; *l; l = e) { e = l + strcspn(l, "\n"); if (*e) *e++ = 0; char *q; uint64_t a = strtoull(l, &q, 16); if (q == l || *q != ':' || (q[1] != ' ' && q[1] != '\t')) continue;
        for (q++; *q == ' ' || *q == '\t';) q++;
        for (char *t = q; *t; t++) if (*t == '\t') *t = ' ';
        d = xr(d, (n + 1) * sizeof *d); d[n++] = (Ins){a, q}; }
    printf("%ld samples\n", total);
    size_t *h = xr(NULL, (c.n + 1) * sizeof *h); long *hn = xr(NULL, (c.n + 1) * sizeof *hn);
    for (size_t i = 0; i < c.n; i++) for (size_t j = 0; j < n; j++) if (d[j].a == c.v[i].a) { size_t k = m++; for (; k && (hn[k - 1] < c.v[i].n || (hn[k - 1] == c.v[i].n && h[k - 1] < j)); k--) { h[k] = h[k - 1]; hn[k] = hn[k - 1]; } h[k] = j; hn[k] = c.v[i].n; break; }
    if (m > top) m = top;
    qsort(h, m, sizeof *h, cmpi);
    for (size_t i = 0; i < m; i++) { long k = 0; for (size_t j = 0; j < c.n; j++) if (c.v[j].a == d[h[i]].a) k = c.v[j].n;
        printf("%5.1f%% %llx | ", 100 * (double)k / (double)total, (unsigned long long)d[h[i]].a);
        for (size_t j = h[i] < 3 ? 0 : h[i] - 3; j <= h[i]; j++) printf("%s%s", d[j].s, j < h[i] ? " ; " : "\n"); }
    char **b = atos(&c, bin, 1), *s = all(fopen(src, "rb")); long part[2] = {0}; enum { ML = 100000 }; long *by = calloc(2 * ML, sizeof *by); if (!by) die("out of memory");
    for (size_t i = 0; i < c.n; i++) { long ln[2] = {-1, -1};
        for (char *l = b[i];; l++) { size_t k = strcspn(l, "\n"), w = 0; const char *at = where(l, k, &w); int f = !strncmp(l, "run ", 4) ? 0 : !strncmp(l, "code_byte ", 10) ? 1 : -1;
            if (at && f >= 0) { const char *co = at + w; while (co[-1] != ':') co--; ln[f] = atol(co); }
            l += k; if (!*l) break; }
        int f = ln[1] >= 0; long v = f ? ln[1] : ln[0] < 0 ? 0 : ln[0]; if (v >= ML) die("line"); by[f * ML + v] += c.v[i].n; part[f] += c.v[i].n; }
    printf("run %.1f%%\ncode_byte %.1f%%\n", 100 * (double)part[0] / (double)total, 100 * (double)part[1] / (double)total);
    for (int f = 1; f >= 0; f--) for (long v = 0; v < ML; v++) { long k = by[f * ML + v]; if (k * 250 <= total) continue;
        const char *l = s; for (long i = 1; i < v && *l; i++) { l += strcspn(l, "\n"); l += !!*l; } while (*l == ' ' || *l == '\t') l++;
        int w = v ? (int)strcspn(l, "\n") : 0; while (w && l[w - 1] == ' ') w--; printf("%5.1f%% %s %ld: %.*s\n", 100 * (double)k / (double)total, f ? "code_byte" : "run", v, w > 110 ? 110 : w, l); }
}
int main(int ac, char **a) {
    int h = ac > 1 && !strcmp(a[1], "hot"); if (h ? ac != 5 && ac != 6 : ac != 4 || strcmp(a[1], "lines")) { fputs("usage: see pcs.c\n", stderr); return 2; }
    if (strchr(a[3], '\'') || strlen(a[3]) > 1000) die("binary path");
    Tab c = samples(all(fopen(a[2], "rb")), a[3], h); if (h) hot(c, a[3], strtoul(a[4], NULL, 10), ac == 6 ? a[5] : "src/entropy/cm.c"); else lines(c, a[3]);
    return 0;
}
