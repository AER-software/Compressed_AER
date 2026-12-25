/* The index of the parser: positions in the order of their first PREFIX bytes, equal ones by position, so that the neighbours of a position
   in that order are its longest matches and the lengths follow from what adjacent ones share. */
#include "parse.h"
#include "bwt/sort.h"
#include "par.h"

enum { PREFIX = 74, SLICES = 64 };
typedef struct { lza_index *z; uint8_t *share; } builder;
static uint32_t slice(const lza_index *z, unsigned j) { return (uint32_t)((uint64_t)z->n * j / SLICES); }

/* rank[i]: for now the position before i in the order */
static void before_job(void *v, unsigned j, unsigned w) {
    lza_index *z = ((builder *)v)->z;
    (void)w;
    for (uint32_t r = slice(z, j); r < slice(z, j + 1); r++) z->rank[z->order[r]] = r ? z->order[r - 1] : UINT32_MAX;
}
static void share_job(void *v, unsigned j, unsigned w) {
    builder *b = v;
    const lza_index *z = b->z;
    const uint8_t *x = z->x;
    uint32_t l = 0, last = UINT32_MAX;
    (void)w;
    for (uint32_t i = slice(z, j); i < slice(z, j + 1); i++) {
        uint32_t q = z->rank[i], m = i > q ? i : q;
        if (i + 24 < z->n && z->rank[i + 24] != UINT32_MAX) __builtin_prefetch(x + z->rank[i + 24]);
        l = q == last + 1 && l && q ? l - 1 : 0;        /* both moved on by one byte */
        last = q;
        if (q == UINT32_MAX) { b->share[i] = 0; continue; }
        while (l < 255 && m + l + 8 <= z->n) {
            uint64_t c, d;
            memcpy(&c, x + i + l, 8);
            memcpy(&d, x + q + l, 8);
            if (c ^= d) { l += (uint32_t)__builtin_ctzll(c) >> 3; goto found; }
            l += 8;
        }
        while (l < 255 && m + l < z->n && x[i + l] == x[q + l]) l++;
found:
        if (l > 255) l = 255;
        b->share[i] = (uint8_t)l;
    }
}
static void rank_job(void *v, unsigned j, unsigned w) {
    builder *b = v;
    lza_index *z = b->z;
    (void)w;
    for (uint32_t r = slice(z, j); r < slice(z, j + 1); r++) {
        uint32_t i = z->order[r];
        if (r + 32 < z->n) __builtin_prefetch(&b->share[z->order[r + 32]]), __builtin_prefetch(&z->rank[z->order[r + 32]], 1);
        z->shared[r] = b->share[i];
        z->rank[i] = r;
    }
}
int lza_index_new(lza_index *z, const aer_allocator *a, int threads, const uint8_t *x, uint32_t n) {
    *z = (lza_index){.x = x, .n = n, .order = aer_alloc(a, (size_t)n * 4), .rank = aer_alloc(a, (size_t)n * 4), .shared = aer_alloc(a, n)};
    builder b = {z, aer_alloc(a, n)};
    int ok = z->order && z->rank && z->shared && b.share && aer_prefix_sort(a, threads, PREFIX, x, n, z->order);
    if (ok) {
        par_for(threads, SLICES, before_job, &b);
        par_for(threads, SLICES, share_job, &b);
        par_for(threads, SLICES, rank_job, &b);
    }
    aer_dealloc(a, b.share);
    return ok;
}
void lza_index_free(lza_index *z, const aer_allocator *a) {
    aer_dealloc(a, z->shared);
    aer_dealloc(a, z->rank);
    aer_dealloc(a, z->order);
}
size_t lza_index_memory(uint32_t n, int threads) { return (size_t)n * 10 + aer_prefix_sort_memory(n, threads); }
