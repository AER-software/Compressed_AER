/* Corpus helper for worker G.
 *   tool split  IN.tar OUTPREFIX            cut a tar at top-level directory changes -> OUTPREFIX.v0, .v1 ...
 *   tool mutate IN OUT RATE SEED [KINDS]    IN followed by an edited copy of IN. RATE = mean bytes between
 *                                           edits, KINDS subset of "sid" (substitute, insert, delete)
 *   tool rename IN OUT N SEED               IN followed by a copy with N distinct identifiers renamed everywhere
 *                                           and N pairs of 2..40-line blocks moved
 * Everything is deterministic in SEED. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static uint64_t rng;
static uint32_t rnd(uint32_t n) { /* splitmix64 */
    uint64_t z = (rng += 0x9E3779B97F4A7C15u);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9u; z = (z ^ (z >> 27)) * 0x94D049BB133111EBu;
    return (uint32_t)((z ^ (z >> 31)) % n);
}
static void die(const char *m) { fprintf(stderr, "tool: %s\n", m); exit(1); }
static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) die(p);
    fseek(f, 0, SEEK_END); long s = ftell(f); rewind(f);
    uint8_t *b = malloc((size_t)s + 1); if (!b || fread(b, 1, (size_t)s, f) != (size_t)s) die("read");
    b[s] = 0; fclose(f); *n = (size_t)s; return b;
}
static void put(const char *p, const uint8_t *b, size_t n) {
    FILE *f = fopen(p, "wb"); if (!f || fwrite(b, 1, n, f) != n || fclose(f)) die(p);
}
static int split(const char *in, const char *pre) {
    size_t n, i = 0, start = 0, pend = 0; uint8_t *b = slurp(in, &n); char top[101] = "", path[1024]; int v = 0, have = 0, longname = 0;
    while (i + 512 <= n) {
        size_t h = i, sz = 0; int meta = b[i + 156] == 'g' || b[i + 156] == 'x' || b[i + 156] == 'L';
        if (!b[i]) { i += 512; pend = i; continue; }          /* zero block stays with the previous part */
        for (int k = 124; k < 136 && b[i + k] >= '0' && b[i + k] <= '7'; k++) sz = sz * 8 + (b[i + k] - '0');
        i += 512 + (sz + 511) / 512 * 512;
        if (meta) { longname = b[h + 156] == 'x'; continue; }
        if (longname) { longname = 0; pend = i; continue; }   /* git puts <sha>.data in the header name then */
        if (b[h + 345]) h += 345;                             /* ustar prefix field holds the leading directories */
        char t[101]; size_t l = 0; while (l < 100 && b[h + l] && b[h + l] != '/') { t[l] = (char)b[h + l]; l++; } t[l] = 0;
        if (have && strcmp(t, top)) {
            snprintf(path, sizeof path, "%s.v%d", pre, v++); put(path, b + start, pend - start); start = pend;
        }
        strcpy(top, t); have = 1; pend = i;
    }
    snprintf(path, sizeof path, "%s.v%d", pre, v++); put(path, b + start, n - start);
    printf("%d parts\n", v); return 0;
}
static int mutate(const char *in, const char *out, uint32_t rate, const char *kinds) {
    size_t n, o, nk = strlen(kinds), edits = 0; uint8_t *b = slurp(in, &n), *d = malloc(n * 3 + 16); if (!d) die("oom");
    memcpy(d, b, n); o = n;
    for (size_t i = 0; i < n; i++) {
        if (rnd(rate)) { d[o++] = b[i]; continue; }
        edits++;
        uint8_t c = b[rnd((uint32_t)n)];                      /* replacement drawn from the file's own histogram */
        switch (kinds[rnd((uint32_t)nk)]) { case 's': d[o++] = c; break; case 'i': d[o++] = c; d[o++] = b[i]; break; default: break; }
    }
    put(out, d, o); printf("edits %zu total %zu\n", edits, o); return 0;
}
static int isid(int c) { return isalnum(c) || c == '_'; }
static int rename_move(const char *in, const char *out, uint32_t N) {
    size_t n; uint8_t *b = slurp(in, &n), *t = malloc(n + 1), *d = malloc(n * 4 + 16); if (!t || !d) die("oom");
    memcpy(t, b, n);
    for (uint32_t k = 0; k < N; k++) {                        /* swap two adjacent line blocks */
        size_t p[3]; p[0] = rnd((uint32_t)n);
        while (p[0] < n && t[p[0]] != '\n') p[0]++;
        p[0]++;
        for (int s = 1; s < 3; s++) { p[s] = p[s - 1]; for (uint32_t l = 2 + rnd(39); l && p[s] < n; l--) { while (p[s] < n && t[p[s]] != '\n') p[s]++; p[s]++; } }
        if (p[2] >= n) continue;
        size_t a = p[1] - p[0], c = p[2] - p[1]; uint8_t *tmp = malloc(a); if (!tmp) die("oom");
        memcpy(tmp, t + p[0], a); memmove(t + p[0], t + p[1], c); memcpy(t + p[0] + c, tmp, a); free(tmp);
    }
    char (*id)[33] = calloc(N, sizeof *id); if (!id) die("oom");
    for (uint32_t k = 0; k < N;) {
        size_t p = rnd((uint32_t)n), l = 0; while (p < n && !isalpha(t[p])) p++;
        while (p && isid(t[p - 1])) p--;
        while (p + l < n && isid(t[p + l]) && l < 33) l++;
        if (l >= 4 && l <= 32) memcpy(id[k++], t + p, l);
    }
    memcpy(d, b, n); size_t o = n, hits = 0;
    for (size_t i = 0; i < n;) {
        size_t l = 0; while (i + l < n && isid(t[i + l])) l++;
        if (!l) { d[o++] = t[i++]; continue; }
        uint32_t k = 0; for (; k < N; k++) if (strlen(id[k]) == l && !memcmp(id[k], t + i, l)) break;
        if (o + l + 8 > n * 4) die("grew too much");
        memcpy(d + o, t + i, l); o += l; i += l;
        if (k < N) { hits++; d[o++] = '_'; d[o++] = (uint8_t)('a' + k % 26); }
    }
    put(out, d, o); printf("renamed %u ids, %zu sites, total %zu\n", N, hits, o); return 0;
}
int main(int c, char **v) {
    if (c == 4 && !strcmp(v[1], "split")) return split(v[2], v[3]);
    if (c >= 6) rng = strtoull(v[5], 0, 10);
    if (c >= 6 && !strcmp(v[1], "mutate")) return mutate(v[2], v[3], (uint32_t)atoi(v[4]), c > 6 ? v[6] : "sid");
    if (c == 6 && !strcmp(v[1], "rename")) return rename_move(v[2], v[3], (uint32_t)atoi(v[4]));
    die("usage: split|mutate|rename, see the top of tool.c"); return 1;
}
