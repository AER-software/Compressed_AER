/* Near-duplicate check between corpus splits. C17.
   usage: overlap FILE... -- FILE...
   Fingerprints every 64-byte window of the left files (rolling hash, 1/16 content-sampled) and prints, for each
   right file, the share of its own sampled windows that also occur on the left. Windows with fewer than
   8 distinct bytes (tar padding, rules) are ignored. No compression, no content is printed. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 64 };
#define MUL UINT64_C(0x9E3779B97F4A7C15)
static uint64_t *set;
static size_t cap, used;

static void die(const char *m) { fprintf(stderr, "overlap: %s\n", m); exit(2); }
static size_t slot(const uint64_t *s, size_t c, uint64_t h) {
    size_t i = (size_t)((h * MUL) >> 20) & (c - 1);
    while (s[i] && s[i] != h) i = (i + 1) & (c - 1);
    return i;
}
static void insert(uint64_t h) {
    if (2 * (used + 1) > cap) {
        size_t nc = cap ? cap * 2 : (size_t)1 << 20;
        uint64_t *n = calloc(nc, sizeof *n);
        if (!n) die("memory");
        for (size_t i = 0; i < cap; i++) if (set[i]) n[slot(n, nc, set[i])] = set[i];
        free(set); set = n; cap = nc;
    }
    size_t i = slot(set, cap, h);
    if (!set[i]) { set[i] = h; used++; }
}
static int varied(const unsigned char *p) {
    unsigned char seen[256] = {0}; int d = 0;
    for (int i = 0; i < W; i++) if (!seen[p[i]]) { seen[p[i]] = 1; if (++d == 8) return 1; }
    return 0;
}
static void scan(const char *path, int query) {
    FILE *f = fopen(path, "rb");
    if (!f || fseek(f, 0, SEEK_END)) die(path);
    long len = ftell(f); rewind(f);
    size_t n = (size_t)len, hit = 0, all = 0;
    unsigned char *x = malloc(n + 1);
    if (!x || fread(x, 1, n, f) != n) die(path);
    fclose(f);
    uint64_t h = 0, top = 1;
    for (int i = 0; i < W; i++) top *= MUL;
    for (size_t i = 0; i < n; i++) {
        h = h * MUL + x[i] + 1;
        if (i >= W) h -= top * (x[i - W] + UINT64_C(1));
        if (i + 1 < W || (h >> 60) || !h || !varied(x + i + 1 - W)) continue;
        if (!query) insert(h);
        else { all++; hit += cap && set[slot(set, cap, h)] == h; }
    }
    free(x);
    if (query) printf("%s,%.2f\n", strrchr(path, '/') ? strrchr(path, '/') + 1 : path, all ? 100.0 * (double)hit / (double)all : 0.0);
}
int main(int argc, char **argv) {
    int query = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--")) { query = 1; puts("file,percent_windows_seen_on_left"); }
        else scan(argv[i], query);
    }
    return query ? 0 : 1;
}
