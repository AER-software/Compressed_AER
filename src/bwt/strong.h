/* Dense coder for the runs of a transformed block: binary decisions, six adaptive probabilities each, a logistic mixer and a final map.
   Integer arithmetic only. FORMAT.md, block type 5, mode 1. */
#ifndef AER_BWT_STRONG_H
#define AER_BWT_STRONG_H
#include "internal.h"
size_t bwt_strong_memory(void);
/* m: bwt_strong_memory() bytes, 16-byte aligned. Returns the size, 0 if above cap. */
size_t bwt_strong_encode(void *m, const uint8_t *l, uint32_t n, uint8_t *out, size_t cap);
int bwt_strong_decode(void *m, const uint8_t *in, size_t z, uint8_t *l, uint32_t n);    /* 0: damaged */
#endif
