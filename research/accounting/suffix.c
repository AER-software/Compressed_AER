/* Offline suffix-array match candidates against the shipped finders (section 4.2). Test-only C17.
   usage: suffix FILE...   one 256 KiB block from the middle of each file, no history.
   For every position the two suffix-array neighbours that start earlier in the text give the longest previous match.
   Prints, per file: positions with a match >= 4, share where chain and tree find that length, CPU ms of each finder,
   and level 9 payload bytes when the parser gets the tree's, the suffix or both kinds of candidates. */
#include "lz/encode.c"
#include "lz/opt.c"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
enum { N = 1 << 18 };
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static uint8_t s[N], out[2 * N], back[N];
static int n, step, sa[N], rk[N], tmp[N], prv[N + 2], nxt[N + 2];
static found cand[N][2];
static int cmp(const void *a, const void *b) {
    int i = *(const int *)a, j = *(const int *)b; if (rk[i] != rk[j]) return rk[i] < rk[j] ? -1 : 1;
    int x = i + step < n ? rk[i + step] : -1, y = j + step < n ? rk[j + step] : -1; return (x > y) - (x < y);
}
static double ms(void) { return 1000.0 * (double)clock() / CLOCKS_PER_SEC; }
static void suffixes(void) {
    for (int i = 0; i < n; i++) sa[i] = i, rk[i] = s[i];
    for (step = 0;; step = step ? 2 * step : 1) { qsort(sa, (size_t)n, sizeof *sa, cmp); tmp[sa[0]] = 0;
        for (int i = 1; i < n; i++) tmp[sa[i]] = tmp[sa[i - 1]] + (cmp(&sa[i - 1], &sa[i]) < 0);
        memcpy(rk, tmp, sizeof *rk * (size_t)n); if (rk[sa[n - 1]] == n - 1) break; }
    /* ranks linked in order; removing positions from the last to the first leaves only earlier ones as neighbours */
    for (int r = 0; r <= n + 1; r++) prv[r] = r - 1, nxt[r] = r + 1;
    for (int i = n - 1; i >= 0; i--) { int r = rk[i] + 1, q[2] = {prv[r], nxt[r]}; nxt[q[0]] = q[1]; prv[q[1]] = q[0]; found *c = cand[i]; c[0] = c[1] = (found){0, 0};
        for (int k = 0, m = 0; k < 2; k++) if (q[k] >= 1 && q[k] <= n) { int p = sa[q[k] - 1]; CHECK(p < i); c[m++] = (found){match_len(s + p, s + i, s + n), (uint32_t)(i - p)}; }
        if (c[0].len > c[1].len || (c[0].len == c[1].len && c[0].dist > c[1].dist)) { found t = c[0]; c[0] = c[1]; c[1] = t; } }  /* the longest last */
}
static size_t coded(aer_lz *z) { /* the region is cached, so the parser takes the candidates in the pool */
    size_t k = aer_lz_encode(z, s, 0, 0, (uint32_t)n, out, sizeof out); CHECK(k); memset(back, 0, sizeof back);
    CHECK(aer_lz_decode(out, k, back, 0, 0, (uint32_t)n) == AER_OK && !memcmp(back, s, (size_t)n)); return k;
}
int main(int ac, char **av) {
    static const aer_allocator heap; size_t sum[3] = {0}; double have = 0, hit[2] = {0};
    puts("file,positions,chain_pct,tree_pct,chain_ms,tree_ms,suffix_ms,tree_bytes,suffix_bytes,both_bytes");
    for (int a = 1; a < ac; a++) {
        FILE *f = fopen(av[a], "rb"); CHECK(f && !fseek(f, 0, SEEK_END)); long size = ftell(f); CHECK(!fseek(f, size > N ? (size - N) / 2 : 0, SEEK_SET)); n = (int)fread(s, 1, N, f); fclose(f); CHECK(n > 16);
        aer_lz *z = aer_lz_new(&heap, 9, 18), *c = NULL; lz_tuning u = levels[5]; u.depth = 256; c = lz_new_tuned(&heap, &u, 18); CHECK(z && c);
        double t0 = ms(); suffixes(); double t1 = ms(); search_region(z, s, 0, 0, (uint32_t)n, (uint32_t)n); double t2 = ms();
        for (int i = 0; i < n && i < 3000; i++) { uint32_t b = 0; for (int p = 0; p < i; p++) { uint32_t l = match_len(s + p, s + i, s + n); if (l > b) b = l; } CHECK(b == cand[i][1].len); } /* against exhaustive search */
        static uint32_t cl[N]; const uint32_t far[LZ_REPS] = {N, N, N}; double t3 = ms(); for (int i = 0; i + 4 <= n; i++) cl[i] = search(c, s, 0, (uint32_t)i, (uint32_t)n, far).len; double t4 = ms();
        work *w = z->opt; found *pool = pool_of(z); long h = 0, g[2] = {0};
        for (int i = 0; i + 4 <= n; i++) { uint32_t l = cand[i][1].len; if (l < 4) continue; h++; g[0] += cl[i] >= l; g[1] += w->first[i + 1] > w->first[i] && pool[w->first[i + 1] - 1].len >= l; }
        size_t b[3]; b[0] = coded(z);
        for (int k = 1; k < 3; k++) { aer_lz_reset(z); z->warm = 0; search_region(z, s, 0, 0, (uint32_t)n, (uint32_t)n);
            static found *old; static uint32_t first[N + 1]; if (!old) old = malloc((size_t)N * POOL * sizeof *old + 4096); CHECK(old); uint32_t used = 0, full = N * POOL; memcpy(old, pool, w->first[n] * sizeof *old); memcpy(first, w->first, sizeof *first * (size_t)(n + 1));
            for (int i = 0; i < n; i++) { w->first[i] = used; uint32_t best = LZ_MIN_MATCH - 1; if (k == 2) for (uint32_t m = first[i]; m < first[i + 1] && used < full; m++) { pool[used++] = old[m]; best = old[m].len; }
                for (int m = 0; m < 2; m++) if (cand[i][m].len > best && used < full) { pool[used++] = cand[i][m]; best = cand[i][m].len; } }
            w->first[n] = used; b[k] = coded(z); }
        const char *nm = strrchr(av[a], '/'); printf("%s,%ld,%.2f,%.2f,%.0f,%.0f,%.0f,%zu,%zu,%zu\n", nm ? nm + 1 : av[a], h, 100.0 * (double)g[0] / (double)(h + !h), 100.0 * (double)g[1] / (double)(h + !h), t4 - t3, t2 - t1, t1 - t0, b[0], b[1], b[2]);
        for (int k = 0; k < 3; k++) sum[k] += b[k];
        have += (double)h; hit[0] += (double)g[0]; hit[1] += (double)g[1]; aer_lz_free(z); aer_lz_free(c); }
    printf("total,%.0f,%.2f,%.2f,,,,%zu,%zu,%zu\n", have, 100 * hit[0] / have, 100 * hit[1] / have, sum[0], sum[1], sum[2]); return 0;
}
