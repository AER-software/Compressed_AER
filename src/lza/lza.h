/* LZ blocks with adaptive entropy coding (block type 4). Tokens of a block decode without the history, so blocks decode in parallel. */
#ifndef AER_LZA_H
#define AER_LZA_H
#include "internal.h"
#include "nib.h"

enum { LZA_MIN = 2, LZA_MAX_RAW = 1 << 20 };
typedef struct { uint32_t ll, ml, d; } lza_seq;     /* literals, then ml >= 2 bytes from d back */
typedef struct {
    lza_seq *seq;
    uint8_t *lit;
    uint8_t *cls, *info;        /* work space: 3 bytes per sequence, 1 per literal */
    uint32_t nseq, nlit;       /* literals not claimed by a sequence end the block */
    int sub;                    /* literals are differences to the byte at the latest distance */
} lza_tokens;

size_t lza_model_size(void);
/* `m` has lza_model_size() bytes. rec has room for LZA_RECS(raw) entries. Returns the payload size, 0 if above cap. */
#define LZA_RECS(raw) ((size_t)(raw) * 6 + 64)
size_t lza_write(const lza_tokens *t, uint32_t start, uint32_t raw, void *m, nib_rec *rec, uint8_t *out, size_t cap);
/* seq has room for raw / 2 + 1 entries, lit and info for raw + 1 bytes, cls for 3 per sequence. Checks everything except the distances. */
aer_status lza_read(lza_tokens *t, uint32_t start, uint32_t raw, void *m, const uint8_t *in, size_t n);
/* Rebuilds base[start..start+raw); distances must stay at or above lo. */
aer_status lza_copy(const lza_tokens *t, uint8_t *base, uint32_t lo, uint32_t start, uint32_t raw);
#endif
