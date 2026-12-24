/* Source model of a corpus (section 3): order 0-2 empirical entropy, runs, long repeats, similarity between files. C17.
   usage: stats MANIFEST DATADIR     (columns 1 and 2 of the manifest: file, family)
   Empirical entropies describe these files; they are not lower bounds, and order 2 leaves out the cost of its counts.
   repeat32: share of bytes inside a match of 32 bytes or more with earlier content of the same file (latest place with the same 8 bytes);
   dist: median log2 distance of those matches; shared: share of sampled 64-byte windows that also occur in another file of the set. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void die(const char *s) { fprintf(stderr, "stats: %s\n", s); exit(1); }
static void *zm(size_t n, size_t k) { void *p = calloc(n, k); if (!p) die("out of memory"); return p; }
enum { TL = 24, W = 64 }; typedef struct { uint64_t h; uint32_t file, multi; } Ent; static Ent *tab;
static Ent *slot(uint64_t h) { uint64_t g = (h ^ h >> 29) * 0xD6E8FEB86659FD93u; size_t i = (size_t)(g >> (64 - TL)); /* not the bits that select windows */ for (size_t k = 0; k < 1u << TL; k++, i = (i + 1) & ((1u << TL) - 1)) if (!tab[i].h || tab[i].h == h) return &tab[i]; die("window table full"); return NULL; }
static uint8_t *slurp(const char *d, const char *f, size_t *n) { char p[1024]; snprintf(p, sizeof p, "%s/%s", d, f); FILE *h = fopen(p, "rb"); if (!h || fseek(h, 0, SEEK_END)) die(p); *n = (size_t)ftell(h); rewind(h); uint8_t *b = zm(*n + 8, 1); if (fread(b, 1, *n, h) != *n) die(p); fclose(h); return b; }
static double shared(const uint8_t *x, size_t n, uint32_t id, int query) { /* rolling hash; windows chosen by content, 1 in 64 */
    uint64_t h = 0, top = 1; const uint64_t M = 0x100000001b3u; for (int i = 0; i < W; i++) top *= M;
    size_t all = 0, hit = 0; for (size_t i = 0; i < n; i++) { h = h * M + x[i] + 1; if (i >= W) h -= top * (x[i - W] + 1u); if (i + 1 < W || (h * 0x9E3779B97F4A7C15u >> 58)) continue;
        Ent *e = slot(h | 1); if (query) { all++; hit += e->multi; } else if (!e->h) *e = (Ent){h | 1, id, 0}; else if (e->file != id) e->multi = 1; }
    return all ? 100 * (double)hit / (double)all : 0;
}
static double ent(const uint32_t *c, size_t ctx) { /* total bits of the byte counts under each context */
    double b = 0; for (size_t i = 0; i < ctx; i++, c += 256) { uint64_t t = 0; for (int k = 0; k < 256; k++) t += c[k]; if (!t) continue; for (int k = 0; k < 256; k++) if (c[k]) b += c[k] * log2((double)t / c[k]); } return b;
}
int main(int ac, char **av) {
    if (ac != 3) { fputs("usage: stats MANIFEST DATADIR\n", stderr); return 2; }
    static char name[512][128], fam[512][48]; int nf = 0; char l[4096]; FILE *m = fopen(av[1], "r"); if (!m || !fgets(l, sizeof l, m)) die(av[1]);
    while (fgets(l, sizeof l, m)) { char *q = l, *r = l; for (; *r; r++) if (*r != '"') *q++ = *r; *q = 0; if (nf == 512 || sscanf(l, "%127[^,],%47[^,]", name[nf], fam[nf]) != 2) die("manifest"); nf++; }
    fclose(m); tab = zm(1u << TL, sizeof *tab); uint32_t *c2 = zm(65536 * 256, 4), *last = zm(1 << 22, 4);
    for (int i = 0; i < nf; i++) { size_t n; uint8_t *x = slurp(av[2], name[i], &n); shared(x, n, (uint32_t)i, 0); free(x); }
    puts("file,family,bytes,alphabet,h0,h1,h2,runs4_pct,repeat32_pct,dist_log2_median,shared_pct");
    for (int i = 0; i < nf; i++) { size_t n; uint8_t *x = slurp(av[2], name[i], &n); if (!n) die("empty file"); static uint32_t c0[256], c1[65536]; memset(c0, 0, sizeof c0); memset(c1, 0, sizeof c1); memset(c2, 0, (size_t)65536 * 256 * 4); memset(last, 0, (size_t)4 << 22);
        size_t run = 0, inrun = 0, rep = 0; uint64_t dist[33] = {0}; int al = 0;
        for (size_t k = 0; k < n; k++) { unsigned a = k ? x[k - 1] : 0, b = k > 1 ? x[k - 2] : 0; c0[x[k]]++; c1[a << 8 | x[k]]++; c2[(size_t)(b << 8 | a) << 8 | x[k]]++; run = k && x[k] == x[k - 1] ? run + 1 : 1; inrun += run == 4 ? 4 : run > 4; }
        for (int k = 0; k < 256; k++) al += c0[k] > 0;
        for (size_t k = 0; k + 8 <= n;) { uint64_t v; memcpy(&v, x + k, 8); uint32_t *s = &last[v * 0x9E3779B97F4A7C15u >> 42]; size_t p = *s, len = 0; *s = (uint32_t)k + 1; if (p--) while (k + len < n && x[p + len] == x[k + len]) len++;
            if (len >= 32) { rep += len; int d = 0; while ((k - p) >> (d + 1)) d++; dist[d] += len; for (size_t j = k + 1; j < k + len && j + 8 <= n; j++) { memcpy(&v, x + j, 8); last[v * 0x9E3779B97F4A7C15u >> 42] = (uint32_t)j + 1; } k += len; } else k++; }
        int med = 0; uint64_t cum = 0; for (; med < 32; med++) if (2 * (cum += dist[med]) >= rep) break;
        double N = (double)n; printf("%s,%s,%zu,%d,%.3f,%.3f,%.3f,%.1f,%.1f,", name[i], fam[i], n, al, ent(c0, 1) / N, ent(c1, 256) / N, ent(c2, 65536) / N, 100 * (double)inrun / N, 100 * (double)rep / N); if (rep) printf("%d", med); printf(",%.1f\n", shared(x, n, (uint32_t)i, 1)); free(x); }
    return 0;
}
