#ifndef AER_SORT_H
#define AER_SORT_H
#include "internal.h"
/* sa gets the n positions in suffix order. 0: no memory, or the content is not suited: it repeats, or a few byte pairs dominate. */
int aer_suffix_sort(const aer_allocator *a, int threads, const uint8_t *x, uint32_t n, uint32_t *sa);
size_t aer_sort_memory(uint32_t n);
/* Order by the first `depth` bytes only, 8 k + 2 of them, equal ones by position; for any content. A byte pair that is very frequent is ordered
   in several runs, one after the other in sa. 0: no memory. */
int aer_prefix_sort(const aer_allocator *a, int threads, uint32_t depth, const uint8_t *x, uint32_t n, uint32_t *sa);
size_t aer_prefix_sort_memory(uint32_t n, int threads);
/* The same order on one thread, for any content; 0: no memory. */
int aer_induced_sort(const aer_allocator *a, const uint8_t *x, uint32_t n, uint32_t *sa);
size_t aer_induced_sort_memory(uint32_t n);
#endif
