/* Internal contract between the frame layer and the block codecs. Owner: lead. */
#ifndef AER_INTERNAL_H
#define AER_INTERNAL_H
#include "aer.h"

void *aer_alloc(const aer_allocator *a, size_t n);
void aer_dealloc(const aer_allocator *a, void *p);

/* Block codecs work on one flat buffer. base[lo..start) is readable history, base[start..end) is the
   block; lo already accounts for RESET and the window, so any distance d with pos-d >= lo is legal.
   Encoders must not modify base. Positions are < 2^31.

   encode: writes at most cap bytes and returns the payload size, or 0 if it does not fit in cap
           (the caller passes cap = raw_len-1 and falls back to RAW).
   decode: writes exactly base[start..end) or returns an error; never touches anything else.
   slide:  the frame layer moved the buffer down by delta bytes; positions < delta are gone.
   reset:  forget all history (RESET block follows). */

typedef struct aer_lz aer_lz;                          /* encoder-only match-finder state */
size_t aer_lz_memory(int level, unsigned window_log);
aer_lz *aer_lz_new(const aer_allocator *a, int level, unsigned window_log);  /* NULL = no memory */
void aer_lz_free(aer_lz *z);
void aer_lz_reset(aer_lz *z);
void aer_lz_slide(aer_lz *z, uint32_t delta);
/* End of the block that should begin at start, in (start, end]. Optional: a caller that uses it must
   then encode exactly that block, and pass the same end until it is reached. */
uint32_t aer_lz_split(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end);
size_t aer_lz_encode(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end,
                     uint8_t *dst, size_t cap);
/* Stateless between blocks. Uses only stack or fixed-size memory (< 64 KiB). */
aer_status aer_lz_decode(const uint8_t *src, size_t n, uint8_t *base, uint32_t lo, uint32_t start,
                         uint32_t end);
#endif
