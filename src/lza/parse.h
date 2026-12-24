/* Match index and parser of LZA blocks; see index.c and parse.c. */
#ifndef AER_LZA_PARSE_H
#define AER_LZA_PARSE_H
#include "lza.h"

typedef struct {
    const uint8_t *x;
    uint32_t n, *order, *rank;  /* positions sorted by content, and where each of them is */
    uint8_t *shared;            /* bytes that order[r] has in common with order[r - 1], at most 255 */
    int history;                /* set by the user if the decoder will know bytes before x[0] */
} lza_index;
/* 0: no memory; lza_index_free then still has to be called. The index does not depend on the threads. */
int lza_index_new(lza_index *z, const aer_allocator *a, int threads, const uint8_t *x, uint32_t n);
void lza_index_free(lza_index *z, const aer_allocator *a);
size_t lza_index_memory(uint32_t n, int threads);

void lza_parse_init(void);
struct lza_parser;
size_t lza_parser_memory(uint32_t raw);
struct lza_parser *lza_parser_init(void *mem, uint32_t raw);
/* Parses x[start..start+raw). t: all arrays allocated as for lza_read. near: candidates tried in the last 512 KiB;
   far: neighbours tried on each side in the index, at most 32; passes: optimal parses. */
void lza_parse(struct lza_parser *p, const lza_index *z, uint32_t start, uint32_t raw, unsigned near, unsigned far, unsigned passes, lza_tokens *t);
#endif
