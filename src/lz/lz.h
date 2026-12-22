/* Private to src/lz and tests/lz. Format: FORMAT.md sections 3-4. */
#ifndef AER_LZ_H
#define AER_LZ_H
#include "internal.h"

enum {
    LZ_MIN_MATCH = 3,
    LZ_MAX_SYM = 123,
    LZ_MAX_CODE = 12,
    LZ_REPS = 3
};
#define LZ_MAX_BLOCK (1u << 24)

static const uint32_t lz_first_reps[LZ_REPS] = {1, 4, 8};

typedef struct {
    uint32_t ll;    /* literals before the match */
    uint32_t ml;    /* match length */
    uint32_t ofv;   /* offset value: 0..2 recent distance, else distance + 2 */
} lz_seq;

static inline uint32_t lz_read32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static inline uint64_t lz_read64(const uint8_t *p) {
    return lz_read32(p) | (uint64_t)lz_read32(p + 4) << 32;
}
static inline unsigned lz_log2(uint32_t v) { return 31u - (unsigned)__builtin_clz(v); }

static inline unsigned lz_bucket(uint32_t v) {
    if (v < 16) return v;
    unsigned n = lz_log2(v);
    return 16 + 4 * (n - 4) + ((v >> (n - 2)) & 3);
}
static inline unsigned lz_bucket_bits(unsigned sym) { return sym < 16 ? 0 : (sym >> 2) - 2; }
static inline uint32_t lz_bucket_base(unsigned sym) {
    return sym < 16 ? sym : (4u + (sym & 3)) << lz_bucket_bits(sym);
}

/* Distance for an offset value, moving it to the front of r. */
static inline uint32_t lz_use_offset(uint32_t r[LZ_REPS], uint32_t ofv) {
    uint32_t d = ofv < LZ_REPS ? r[ofv] : ofv - 2;
    if (ofv != 0) {
        if (ofv != 1) r[2] = r[1];
        r[1] = r[0];
        r[0] = d;
    }
    return d;
}

typedef struct {
    uint8_t hash_log, chain_log;    /* upper limits, reduced for small windows */
    uint16_t depth;                 /* candidates per search */
    uint16_t nice;                  /* a match this long ends the search */
    uint8_t lazy;                   /* positions of lookahead */
    uint8_t arrivals;               /* optimal parser: states kept per position, 0 = lazy parser */
    uint8_t passes;                 /* optimal parser: price iterations */
} lz_tuning;

enum { HASH3_LOG = 14, HASH3_REACH = 1 << 12 };

/* Tables hold position + bias, so slide and reset only change bias. An entry below lo + bias is
   dead, and 0 is always dead because bias >= 1. */
struct aer_lz {
    aer_allocator alloc;
    lz_tuning t;
    uint32_t bias;
    uint32_t next;          /* first position not yet in the tables */
    uint32_t top;           /* end of the last block */
    uint32_t chain_mask, max_block;
    uint32_t *head, *head3; /* newest position per hash; tree roots for the optimal parser */
    uint32_t *chain;        /* previous position, or two tree children per position */
    void *opt;              /* workspace of opt.c */
    uint32_t region;        /* end of the positions whose matches opt has cached, 0 = none */
    int warm;               /* opt holds prices from an earlier block */
    lz_seq *seq;
    uint8_t *scratch;
};

static inline uint32_t hash4(const aer_lz *z, uint32_t v) {
    return (v * 2654435761u) >> (32 - z->t.hash_log);
}
static inline uint32_t hash3(uint32_t v) { return ((v << 8) * 506832829u) >> (32 - HASH3_LOG); }

static inline uint32_t match_len(const uint8_t *a, const uint8_t *b, const uint8_t *end) {
    const uint8_t *s = b;
    while (end - b >= 8) {
        uint64_t x = lz_read64(a) ^ lz_read64(b);
        if (x) return (uint32_t)(b - s) + ((unsigned)__builtin_ctzll(x) >> 3);
        a += 8;
        b += 8;
    }
    while (b < end && *a == *b) a++, b++;
    return (uint32_t)(b - s);
}

/* Optimal code lengths <= LZ_MAX_CODE for n <= 256 counts, at least two of them nonzero. */
void lz_code_lengths(const uint32_t *count, unsigned n, uint8_t *len);

/* Writes the payload for a parse of src[0..n). scratch holds n bytes. 0 if it exceeds cap. */
size_t lz_emit(const uint8_t *src, uint32_t n, const lz_seq *seq, uint32_t nseq,
               uint8_t *scratch, uint8_t *dst, size_t cap);

/* aer_lz_new with explicit parameters, for experiments. */
aer_lz *lz_new_tuned(const aer_allocator *a, const lz_tuning *t, unsigned window_log);

/* Match finder and parser: fills *seq (owned by z), returns the number of sequences. */
uint32_t lz_parse(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end,
                  const lz_seq **seq);

/* Binary-tree finder and price-based parser (opt.c). */
size_t lz_opt_memory(const lz_tuning *t, uint32_t max_block);
uint32_t lz_parse_opt(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end);
uint32_t lz_split_opt(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end);

/* End of the block that should begin at start, in (start, end]. Optional: a caller that uses it must
   then encode exactly that block, and pass the same end until it is reached. */
uint32_t aer_lz_split(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end);
#endif
