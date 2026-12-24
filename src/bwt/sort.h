#ifndef AER_SORT_H
#define AER_SORT_H
#include "internal.h"
/* sa gets the n positions in suffix order. 0: no memory, or the content is not suited: it repeats, or a few byte pairs dominate. */
int aer_suffix_sort(const aer_allocator *a, int threads, const uint8_t *x, uint32_t n, uint32_t *sa);
size_t aer_sort_memory(uint32_t n);
/* The same order on one thread, for any content; 0: no memory. */
int aer_induced_sort(const aer_allocator *a, const uint8_t *x, uint32_t n, uint32_t *sa);
size_t aer_induced_sort_memory(uint32_t n);
#endif
