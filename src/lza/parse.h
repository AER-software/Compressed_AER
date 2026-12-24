/* Match index and parser of LZA blocks; see parse.c. */
#ifndef AER_LZA_PARSE_H
#define AER_LZA_PARSE_H
#include "lza.h"

typedef struct {
    const uint8_t *x;
    uint32_t n;
    unsigned log;               /* bits of the hashes */
    uint32_t *far;              /* n entries: previous position with the same 7 bytes */
} lza_index;
void lza_index_range(lza_index *z, uint32_t from, uint32_t to, uint32_t *first, uint32_t *last);
void lza_index_join(lza_index *z, uint32_t *head, const uint32_t *first, const uint32_t *last);

void lza_parse_init(void);
struct lza_parser;
size_t lza_parser_memory(uint32_t raw);
struct lza_parser *lza_parser_init(void *mem, uint32_t raw);
/* Parses x[start..start+raw). t: all arrays allocated as for lza_read. near, far: candidates tried in and beyond the last 512 KiB; passes: optimal parses. */
void lza_parse(struct lza_parser *p, const lza_index *z, uint32_t start, uint32_t raw, unsigned near, unsigned far, unsigned passes, lza_tokens *t);
#endif
