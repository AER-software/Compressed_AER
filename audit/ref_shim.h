#include <stddef.h>
#include <stdint.h>
/* 0 or the aer_status number of the error. *out is malloced (may be NULL). */
int ref_decode(const uint8_t *src, size_t n, uint64_t limit, uint8_t **out, size_t *out_n, size_t *used);
