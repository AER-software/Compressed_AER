/* compressed-aer: public C17 API. Experimental. See FORMAT.md. */
#ifndef AER_H
#define AER_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define AER_VERSION "0.1.0"

typedef enum {
    AER_OK = 0,
    AER_MORE = 1,            /* not finished: supply more input or more output space */
    AER_E_TRUNCATED = -1,
    AER_E_CORRUPT = -2,
    AER_E_CHECKSUM = -3,
    AER_E_UNSUPPORTED = -4,
    AER_E_OUTPUT_LIMIT = -5,
    AER_E_MEMORY_LIMIT = -6,
    AER_E_NOMEM = -7,
    AER_E_PARAM = -8
} aer_status;

/* Allocator hooks. Both NULL selects malloc/free. With threads > 1 they are called from several threads at a time. */
typedef struct {
    void *(*alloc)(void *opaque, size_t size);
    void (*free)(void *opaque, void *ptr);
    void *opaque;
} aer_allocator;

typedef struct {
    int level;               /* 0 store, 1..9 LZ, 10 CM planned to the archive decode budget, 11 strongest CM,
                                12 parallel: LZA and BWT blocks */
    unsigned window_log;     /* 10..30, 0 = chosen from level and content_size */
    uint32_t block_size;     /* 0 = default; <= min(2^window_log, 2^24); no effect at level 12 */
    uint32_t reset_blocks;   /* RESET every this many blocks, 0 = first block only; level 10, 11: at least 65536 bytes; no effect at level 12 */
    int checksum;            /* nonzero = store the content checksum */
    uint64_t content_size;   /* UINT64_MAX = unknown */
    aer_allocator allocator;
    int threads;             /* at most this many, for levels 10 and 12; 0 = 1. The output does not depend on it */
} aer_params;

typedef struct {
    uint64_t max_output;     /* OUTPUT_LIMIT above this */
    size_t max_memory;       /* MEMORY_LIMIT above this; counts decoder heap */
    aer_allocator allocator;
    int threads;             /* at most this many, for LZA and BWT blocks; 0 = 1. They end with aer_dec_free at the latest */
} aer_limits;

typedef struct {
    uint64_t content_size;   /* UINT64_MAX = not stored */
    unsigned window_log;
    int has_checksum;
    size_t header_size;
} aer_frame_info;

typedef struct {
    unsigned type;           /* 0 raw, 1 run, 2 lz, 3 cm, 4 lza, 5 bwt, 6 words */
    int reset, last;
    uint32_t raw_len;        /* after type 6, up to the next reset, this counts coded text, not content */
    uint32_t payload_len;
    size_t header_size;
} aer_block_info;

const char *aer_version(void);
const char *aer_strerror(aer_status st);

void aer_params_init(aer_params *p);   /* archive defaults */
void aer_limits_init(aer_limits *l);   /* 4 GiB output, 256 MiB memory */

/* Largest frame for n bytes with any valid parameters whose block_size is 0. SIZE_MAX if it overflows. */
size_t aer_compress_bound(size_t n);
/* Heap bytes needed; 0 on invalid parameters. */
size_t aer_encoder_memory(const aer_params *p);

/* One shot. On error *dst_len is 0 and dst contents are unspecified. */
aer_status aer_encode(void *dst, size_t dst_cap, size_t *dst_len,
                      const void *src, size_t src_len, const aer_params *p);
/* *consumed gets the frame length; trailing bytes are left to the caller. */
aer_status aer_decode(void *dst, size_t dst_cap, size_t *dst_len,
                      const void *src, size_t src_len, size_t *consumed,
                      const aer_limits *l);

/* Header parsing. AER_E_TRUNCATED if n is too small. */
aer_status aer_read_frame_info(const void *src, size_t n, aer_frame_info *out);
aer_status aer_read_block_info(const void *src, size_t n, aer_block_info *out);

/* Streaming. The object owns all of its memory; the caller owns in and out. Every call reports the
   bytes consumed and produced, and zero-length calls are valid. After an error the object only accepts
   free and returns the same error again. */
typedef struct aer_enc aer_enc;
typedef struct aer_dec aer_dec;

aer_status aer_enc_new(aer_enc **e, const aer_params *p);
/* AER_OK: all input consumed. AER_MORE: output space ran out, call again with the rest. */
aer_status aer_enc_update(aer_enc *e, const void *in, size_t in_len, size_t *consumed,
                          void *out, size_t out_cap, size_t *produced);
/* AER_MORE until every byte has been produced, then AER_OK. */
aer_status aer_enc_finish(aer_enc *e, void *out, size_t out_cap, size_t *produced);
void aer_enc_free(aer_enc *e);

aer_status aer_dec_new(aer_dec **d, const aer_limits *l);
/* AER_OK: frame complete and verified. AER_MORE: needs input or output space. */
aer_status aer_dec_update(aer_dec *d, const void *in, size_t in_len, size_t *consumed,
                          void *out, size_t out_cap, size_t *produced);
/* Declares end of input: AER_OK if complete, else AER_E_TRUNCATED. */
aer_status aer_dec_finish(aer_dec *d);
void aer_dec_free(aer_dec *d);

#ifdef __cplusplus
}
#endif
#endif
