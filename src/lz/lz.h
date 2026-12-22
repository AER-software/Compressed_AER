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

/* Optimal code lengths <= LZ_MAX_CODE for n <= 256 counts, at least two of them nonzero. */
void lz_code_lengths(const uint32_t *count, unsigned n, uint8_t *len);

/* Writes the payload for a parse of src[0..n). scratch holds n bytes. 0 if it exceeds cap. */
size_t lz_emit(const uint8_t *src, uint32_t n, const lz_seq *seq, uint32_t nseq,
               uint8_t *scratch, uint8_t *dst, size_t cap);

/* Match finder and parser: fills *seq (owned by z), returns the number of sequences. */
uint32_t lz_parse(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end,
                  const lz_seq **seq);
#endif
