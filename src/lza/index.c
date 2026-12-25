/* The index of the parser: positions in the order of their first PREFIX bytes, equal ones by position, so that the neighbours of a position
   in that order are its longest matches and the lengths follow from what adjacent ones share. */
#include "parse.h"
#include "bwt/sort.h"
#include "par.h"

enum { PREFIX = 74, SLICES = 64 };
static uint32_t slice(const lza_index *z, unsigned j) { return (uint32_t)((uint64_t)z->n * j / SLICES); }

/* What two positions share, at most 255. */
static uint8_t common(const uint8_t *x, uint32_t n, uint32_t a, uint32_t b) {
    uint32_t l = 0, most = n - (a > b ? a : b);
    if (most > 255) most = 255;
    for (; l + 8 <= most; l += 8) {
        uint64_t c, d;
        memcpy(&c, x + a + l, 8);
        memcpy(&d, x + b + l, 8);
        if (c ^= d) return (uint8_t)(l + ((uint32_t)__builtin_ctzll(c) >> 3));
    }
    while (l < most && x[a + l] == x[b + l]) l++;
    return (uint8_t)l;
}
/* In the sorted order: only the text and the rank of the new position are far away. */
static void rank_job(void *v, unsigned j, unsigned w) {
    lza_index *z = v;
    (void)w;
    for (uint32_t r = slice(z, j); r < slice(z, j + 1); r++) {
        uint32_t i = z->order[r];
        if (r + 32 < z->n) __builtin_prefetch(z->x + z->order[r + 32]), __builtin_prefetch(&z->rank[z->order[r + 32]], 1);
        z->shared[r] = r ? common(z->x, z->n, i, z->order[r - 1]) : 0;
        z->rank[i] = r;
    }
}
int lza_index_new(lza_index *z, const aer_allocator *a, int threads, const uint8_t *x, uint32_t n) {
    *z = (lza_index){.x = x, .n = n, .order = aer_alloc(a, (size_t)n * 4), .rank = aer_alloc(a, (size_t)n * 4), .shared = aer_alloc(a, n)};
    if (!z->order || !z->rank || !z->shared || !aer_prefix_sort(a, threads, PREFIX, x, n, z->order)) return 0;
    par_for(threads, SLICES, rank_job, z);
    return 1;
}
void lza_index_free(lza_index *z, const aer_allocator *a) {
    aer_dealloc(a, z->shared);
    aer_dealloc(a, z->rank);
    aer_dealloc(a, z->order);
}
size_t lza_index_memory(uint32_t n, int threads) { return (size_t)n * 9 + aer_prefix_sort_memory(n, threads); }
