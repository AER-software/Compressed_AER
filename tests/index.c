/* The match index of LZA blocks: a permutation, sorted by its prefix, with exact shared lengths, the same for any number of threads. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lza/parse.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s (kind %d, n %u)\n", __FILE__, __LINE__, #c, kind, n); exit(1); } } while (0)
enum { DEPTH = 74, MOST = 5000000 };
static void *get(void *o, size_t n) { (void)o; return malloc(n ? n : 1); }
static void put(void *o, void *p) { (void)o; free(p); }
static uint32_t seed = 5;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }

/* n records of 10 bytes on which the median of three of src/bwt/sort.c is always the second smallest key. Found by the auditor of RC2, who made
   4 MB of them take 104 s of CPU time. */
static void hostile(uint8_t *out, uint32_t n) {
    uint32_t *a = malloc(n * 4ul), *key = malloc(n * 4ul), *b = a, next = 0;
    if (!a || !key) exit(2);
    for (uint32_t i = 0; i < n; i++) a[i] = i, key[i] = UINT32_MAX;
    for (uint32_t m = n; m > 16;) {
        uint32_t q = b[m / 2], lt = 0, gt = m;
        key[b[m / 8]] = next++;
        key[q] = next++;
        for (uint32_t i = 0; i < gt;) {
            uint32_t k = key[b[i]], j = k < key[q] ? lt++ : k > key[q] ? --gt : i, t = b[i];
            b[i] = b[j];
            b[j] = t;
            i += k <= key[q];
        }
        b += gt;
        m -= gt;
    }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = key[i] == UINT32_MAX ? next++ : key[i];
        out[10 * i] = out[10 * i + 1] = 'A';
        for (int j = 9; j > 1; j--, k /= 150) out[10 * i + (unsigned)j] = (uint8_t)('B' + k % 150);
    }
    free(a); free(key);
}

int main(void) {
    static const aer_allocator heap = {get, put, NULL};
    static const uint32_t len[] = {1, 2, 9, 77, 5000, 300001, MOST};
    uint8_t *x = malloc(MOST), *seen = malloc(MOST);
    if (!x || !seen) return 2;
    for (int kind = 0; kind < 4; kind++)
        for (unsigned k = 0; k < sizeof len / sizeof *len; k++) {
            uint32_t n = len[k], runs = 0;
            /* zeros (one byte pair in several runs), noise, a period, copies of parts */
            for (uint32_t i = 0; i < n; i++) x[i] = (uint8_t)(kind == 0 ? 0 : kind == 1 ? rnd() >> 9 : kind == 2 ? i % 251 : i > 999 && i % 1000 ? x[i - 700 - i / 1000 % 300] : rnd() >> 9);
            lza_index a, b;
            CHECK(lza_index_new(&a, &heap, 1, x, n) && lza_index_new(&b, &heap, 7, x, n));
            CHECK(!memcmp(a.order, b.order, (size_t)n * 4) && !memcmp(a.rank, b.rank, (size_t)n * 4) && !memcmp(a.shared, b.shared, n));
            memset(seen, 0, n);
            for (uint32_t r = 0; r < n; r++) {
                uint32_t i = a.order[r];
                CHECK(i < n && !seen[i] && a.rank[i] == r);
                seen[i] = 1;
                if (!r) { CHECK(!a.shared[0]); continue; }
                uint32_t q = a.order[r - 1], m = i > q ? i : q, l = 0;
                while (l < 255 && m + l < n && x[i + l] == x[q + l]) l++;
                CHECK(a.shared[r] == l);
                if (l >= DEPTH) { if (q > i) runs++; }              /* equal: by position, but for the borders of runs */
                else if (m + l < n) { if (x[q + l] > x[i + l]) runs++; }
                else if (i > q) runs++;                             /* a prefix of the other comes first */
            }
            CHECK(runs <= (n >> 21) + 8);                           /* at the very end missing bytes count as zeros */
            lza_index_free(&a, &heap);
            lza_index_free(&b, &heap);
        }
    hostile(x, 50000);
    lza_index z;
    clock_t c = clock();
    if (!lza_index_new(&z, &heap, 1, x, 500000)) return 2;
    double t = (double)(clock() - c) / CLOCKS_PER_SEC;
    lza_index_free(&z, &heap);
    if (t > 0.8) { printf("FAIL hostile content takes %.1f s\n", t); return 1; }     /* 1.6 s without the heap sort, 0.04 with it */
    free(x); free(seen);
    printf("index: ok\n");
    return 0;
}
