/* Block-sorting blocks (block type 5): Burrows-Wheeler transform with parallel sorting, coding and inversion inside one block. */
#ifndef AER_BWT_H
#define AER_BWT_H
#include "internal.h"

enum { BWT_MAX_RAW = 1 << 24, BWT_MIN_RAW = 1 << 12 };
/* strong: dense entropy stage, one thread, about 40 ns per byte. Returns the payload size, or 0 if it does not fit in cap, memory is short, or the block is too repetitive for the sorter. */
size_t aer_bwt_encode(const aer_allocator *a, int threads, int strong, const uint8_t *x, uint32_t n, uint8_t *out, size_t cap);
size_t aer_bwt_encode_memory(uint32_t n, int threads);
/* mem: aer_bwt_decode_memory(n, threads) bytes, aligned like malloc's. */
aer_status aer_bwt_decode(void *mem, int threads, const uint8_t *in, size_t len, uint8_t *x, uint32_t n);
size_t aer_bwt_decode_memory(uint32_t n, int threads);
#endif
