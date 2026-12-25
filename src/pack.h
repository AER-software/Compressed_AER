/* Whole contents as LZA and BWT blocks (types 4 and 5), coded and decoded on several threads. The bytes do not depend on their number. */
#ifndef AER_PACK_H
#define AER_PACK_H
#include "internal.h"

enum { T_RAW, T_RUN, T_LZ, T_CM, T_LZA, T_BWT, T_WORDS };
enum { TAG_RESET = 8, TAG_LAST = 128 };
enum { PACK_BWT,        /* dense BWT blocks; fails if one of them does not shrink */
       PACK_LZA,        /* LZA blocks, slow parser */
       PACK_FAST };     /* per region LZA blocks or fast BWT blocks, whichever a sample favours */
enum { PACK_MAX = 1 << 26, PACK_REGION = 1 << 24 };

size_t aer_put_varint(uint8_t *p, uint64_t v);
/* Blocks for x[0..n), 0 < n <= PACK_MAX. The first carries RESET if `first`, the last LAST if `last`. *out is allocated with a. Returns their size, 0 if a BWT block does not
   shrink, SIZE_MAX if there is no memory. */
size_t aer_pack(const aer_allocator *a, int threads, int how, int first, int last, const uint8_t *x, uint32_t n, uint8_t **out);

size_t aer_pack_memory(uint32_t n, int threads);         /* at most, without *out */

enum { JOB_PLAIN, JOB_BOOK, JOB_CODED };                 /* content; dictionary of word codes; text coded with it */
typedef struct { size_t at, len; uint32_t raw; int reset, kind; } aer_lza_job;

/* Decoder for LZA blocks: a ring of slots. Threads read the tokens of all blocks in it and expand coded text, the caller takes the blocks out in order. */
typedef struct aer_unpack aer_unpack;
size_t aer_unpack_memory(int threads);                   /* what aer_unpack_new takes if it gets it */
/* Uses fewer threads if `room` bytes do not suffice; *used gets the size. NULL: *used is 0 if room is short even for one. */
aer_unpack *aer_unpack_new(const aer_allocator *a, int threads, size_t room, size_t *used);
void aer_unpack_free(aer_unpack *u);
uint8_t *aer_unpack_slot(aer_unpack *u);                 /* LZA_MAX_RAW bytes for the next payload; NULL if a block must be taken first */
/* Hands over the payload of b->len bytes in that slot; b->at: content offset. */
void aer_unpack_put(aer_unpack *u, const aer_lza_job *b);
const aer_lza_job *aer_unpack_next(const aer_unpack *u);  /* the oldest block; there must be one */
/* Rebuilds it at base + start and frees its slot. origin and window as in internal.h; a block with reset starts its own origin. */
aer_status aer_unpack_take(aer_unpack *u, uint8_t *base, size_t origin, size_t window, size_t start);
/* The same for JOB_BOOK and JOB_CODED, where base holds everything since the dictionary and b->at counts from there. *x is the text the block stands for (none for a
   dictionary), valid until aer_unpack_drop, which frees the slot. */
aer_status aer_unpack_text(aer_unpack *u, uint8_t *base, const uint8_t **x, size_t *n);
void aer_unpack_drop(aer_unpack *u);
/* Expands coded text that is no LZA block. The ring must be empty; *x stays valid until the next slot is used. */
aer_status aer_unpack_expand(aer_unpack *u, const uint8_t *y, size_t n, const uint8_t **x, size_t *len);
#endif
