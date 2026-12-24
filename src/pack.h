/* Whole contents as LZA and BWT blocks (types 4 and 5), coded and decoded on several threads. The bytes do not depend on their number. */
#ifndef AER_PACK_H
#define AER_PACK_H
#include "internal.h"

enum { T_RAW, T_RUN, T_LZ, T_CM, T_LZA, T_BWT };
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

/* Decoder for runs of LZA blocks. */
typedef struct { size_t at, len; uint32_t raw; int reset; } aer_lza_job;     /* payload in[at..at+len) */
typedef struct aer_unpack aer_unpack;
size_t aer_unpack_memory(int threads);                   /* what aer_unpack_new takes if it gets it */
/* Uses fewer threads if `room` bytes do not suffice; *used gets the size. NULL: *used is 0 if room is short even for one. */
aer_unpack *aer_unpack_new(const aer_allocator *a, int threads, size_t room, size_t *used);
void aer_unpack_free(aer_unpack *u);
/* Rebuilds base[start..] for k blocks in order. lo and window as in internal.h; content: content offset of start. */
aer_status aer_unpack_run(aer_unpack *u, const aer_lza_job *jobs, unsigned k, const uint8_t *in, uint8_t *base, size_t origin, size_t window, size_t start, uint64_t content);
#endif
