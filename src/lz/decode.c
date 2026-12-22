/* LZ block decoder. Untrusted input: every count, symbol and distance is checked before use. */
#include "lz.h"
#include <string.h>

enum { TABLE = 1 << LZ_MAX_CODE, CHUNK = 512 };

typedef struct {
    const uint8_t *p, *end;
    uint64_t acc;
    unsigned have;      /* valid bits in acc */
    uint64_t pad;       /* zero bytes invented after the end */
} bits;

/* At least 56 valid bits afterwards. Bits past the end read as zero and are caught by bits_done. */
static inline void refill(bits *b) {
    if (b->end - b->p >= 8) {
        b->acc |= lz_read64(b->p) << b->have;
        b->p += (63 - b->have) >> 3;
        b->have |= 56;
    } else {
        for (; b->have <= 56; b->have += 8) {
            if (b->p < b->end) b->acc |= (uint64_t)*b->p++ << b->have;
            else b->pad++;
        }
    }
}
static inline uint32_t take(bits *b, unsigned n) {
    uint32_t v = (uint32_t)(b->acc & (((uint64_t)1 << n) - 1));
    b->acc >>= n;
    b->have -= n;
    return v;
}
/* Exactly the last byte reached, and zero padding. */
static int bits_done(const bits *b) {
    uint64_t left = (uint64_t)(b->end - b->p) * 8 + b->have;
    if (left < b->pad * 8 || left - b->pad * 8 > 7) return 0;
    return (b->acc & (((uint64_t)1 << (left - b->pad * 8)) - 1)) == 0;
}

typedef struct {
    unsigned mode;          /* format mode, or 3 for an empty stream */
    bits b;                 /* mode 0 uses only p and end */
    uint8_t value;
    uint16_t table[TABLE];  /* symbol | length << 8, indexed by the next 12 bits */
} stream;

static int get_varint(const uint8_t **pp, const uint8_t *end, uint64_t *v) {
    const uint8_t *p = *pp;
    *v = 0;
    for (unsigned shift = 0; shift < 70; shift += 7) {
        if (p == end) return 0;
        uint8_t c = *p++;
        if (shift == 63 && c > 1) return 0;
        *v |= (uint64_t)(c & 127) << shift;
        if (c < 128) {
            *pp = p;
            return c != 0 || shift == 0;
        }
    }
    return 0;
}

typedef struct { const uint8_t *p, *end; int high; } nibbles;
static int nibble(nibbles *r) {         /* 16 = out of input */
    if (r->p == r->end) return 16;
    if (r->high) { r->high = 0; return *r->p++ >> 4; }
    r->high = 1;
    return *r->p & 15;
}

static int read_table(const uint8_t **pp, const uint8_t *end, unsigned max_sym, uint16_t *table) {
    const uint8_t *p = *pp;
    uint8_t len[256];
    unsigned n = 0, count[LZ_MAX_CODE + 1] = {0};
    if (p == end) return 0;
    unsigned total = *p++ + 1u;
    if (total > max_sym + 1) return 0;
    nibbles r = {p, end, 0};
    while (n < total) {
        int c = nibble(&r);
        if (c > 15) return 0;
        unsigned v = (unsigned)c, run = 1;
        if (c >= 13) {
            int a = nibble(&r), b = c == 15 ? nibble(&r) : 0;
            if (a > 15 || b > 15 || (c == 13 && n == 0)) return 0;
            v = c == 13 ? len[n - 1] : 0;
            run = c == 15 ? (unsigned)(16 * a + b + 19) : (unsigned)a + 3;
            if (run > total - n) return 0;
        }
        count[v] += run;
        memset(len + n, (int)v, run);
        n += run;
    }
    if (r.high && nibble(&r) != 0) return 0;
    if (len[total - 1] == 0) return 0;

    uint32_t next[LZ_MAX_CODE + 1], code = 0;
    for (unsigned l = 1; l <= LZ_MAX_CODE; l++) {
        next[l] = code;                         /* first code of length l, left-aligned to 12 bits */
        code += count[l] << (LZ_MAX_CODE - l);
    }
    if (code != TABLE) return 0;                /* incomplete or oversubscribed */

    for (unsigned s = 0; s < total; s++) {
        unsigned l = len[s];
        if (l == 0) continue;
        unsigned c = next[l], rev = 0;
        next[l] += 1u << (LZ_MAX_CODE - l);
        for (unsigned i = 0; i < LZ_MAX_CODE; i++) rev |= ((c >> i) & 1) << (LZ_MAX_CODE - 1 - i);
        for (; rev < TABLE; rev += 1u << l) table[rev] = (uint16_t)(s | l << 8);
    }
    *pp = r.p;
    return 1;
}

static int open_stream(stream *s, const uint8_t **pp, const uint8_t *end, uint64_t count,
                       unsigned max_sym) {
    const uint8_t *p = *pp;
    s->mode = 3;
    if (count == 0) return 1;
    if (p == end) return 0;
    s->mode = *p++;
    uint64_t nbytes;
    switch (s->mode) {
    case 0:
        nbytes = count;
        break;
    case 1:
        if (p == end || *p > max_sym) return 0;
        s->value = *p++;
        nbytes = 0;
        break;
    case 2:
        if (!read_table(&p, end, max_sym, s->table) || !get_varint(&p, end, &nbytes)) return 0;
        break;
    default:
        return 0;
    }
    if (nbytes > (uint64_t)(end - p)) return 0;
    s->b = (bits){p, p + nbytes, 0, 0, 0};
    if (s->mode == 0 && max_sym < 255)
        for (uint64_t i = 0; i < nbytes; i++)
            if (p[i] > max_sym) return 0;
    *pp = p + nbytes;
    return 1;
}

static inline uint8_t symbol(bits *b, const uint16_t *table) {
    unsigned e = table[b->acc & (TABLE - 1)];
    b->acc >>= e >> 8;
    b->have -= e >> 8;
    return (uint8_t)e;
}

/* The next n symbols; the caller never asks for more than the stream's count in total. */
static void read_symbols(stream *s, uint8_t *out, size_t n) {
    if (s->mode == 0) {
        memcpy(out, s->b.p, n);
        s->b.p += n;
    } else if (s->mode == 1) {
        memset(out, s->value, n);
    } else if (s->mode == 2) {
        bits b = s->b;
        for (; n >= 4; n -= 4, out += 4) {
            refill(&b);
            out[0] = symbol(&b, s->table);
            out[1] = symbol(&b, s->table);
            out[2] = symbol(&b, s->table);
            out[3] = symbol(&b, s->table);
        }
        refill(&b);
        while (n--) *out++ = symbol(&b, s->table);
        s->b = b;
    }
}
static int stream_done(const stream *s) { return s->mode != 2 || bits_done(&s->b); }

aer_status aer_lz_decode(const uint8_t *src, size_t n, uint8_t *base, uint32_t lo, uint32_t start,
                         uint32_t end) {
    const uint8_t *p = src, *src_end = src + n;
    uint64_t nseq, nlit;
    uint32_t raw = end - start;
    stream s[3];

    if (!get_varint(&p, src_end, &nseq) || !get_varint(&p, src_end, &nlit)) return AER_E_CORRUPT;
    if (nlit > raw || nseq > (raw - nlit) / LZ_MIN_MATCH) return AER_E_CORRUPT;

    /* Literals are decoded to the end of the block and moved down as they are used. The gap between
       the write position and the next literal is the number of match bytes still allowed. */
    uint32_t pos = start, lit = end - (uint32_t)nlit;
    if (!open_stream(&s[0], &p, src_end, nlit, 255)) return AER_E_CORRUPT;
    if (nlit != 0) read_symbols(&s[0], base + lit, nlit);
    if (!stream_done(&s[0])) return AER_E_CORRUPT;

    for (int i = 0; i < 3; i++)
        if (!open_stream(&s[i], &p, src_end, nseq, LZ_MAX_SYM)) return AER_E_CORRUPT;
    bits x = {p, src_end, 0, 0, 0};
    uint32_t reps[LZ_REPS];
    memcpy(reps, lz_first_reps, sizeof reps);

    uint8_t sym[3][CHUNK];
    while (nseq != 0) {
        unsigned m = nseq < CHUNK ? (unsigned)nseq : CHUNK;
        nseq -= m;
        for (int i = 0; i < 3; i++) read_symbols(&s[i], sym[i], m);
        for (unsigned i = 0; i < m; i++) {
            unsigned a = sym[0][i], b = sym[1][i], c = sym[2][i];
            refill(&x);
            uint32_t ll = lz_bucket_base(a) + take(&x, lz_bucket_bits(a));
            uint32_t ml = lz_bucket_base(b) + take(&x, lz_bucket_bits(b)) + LZ_MIN_MATCH;
            refill(&x);
            uint32_t d = lz_use_offset(reps, lz_bucket_base(c) + take(&x, lz_bucket_bits(c)));

            uint32_t gap = lit - pos;
            if (ll > end - lit || ml > gap) return AER_E_CORRUPT;
            if (gap >= 16 && end - lit - ll >= 16)
                for (uint32_t k = 0; k < ll; k += 16) memcpy(base + pos + k, base + lit + k, 16);
            else
                memmove(base + pos, base + lit, ll);
            pos += ll;
            lit += ll;

            if (d == 0 || d > pos - lo) return AER_E_CORRUPT;
            uint8_t *out = base + pos;
            const uint8_t *from = out - d;
            pos += ml;
            if (d >= 16 && gap - ml >= 16) {
                for (uint32_t k = 0; k < ml; k += 16) memcpy(out + k, from + k, 16);
            } else {
                for (; ml > d; d *= 2) {        /* each round doubles the repeated pattern */
                    memcpy(out, from, d);
                    out += d;
                    ml -= d;
                }
                memcpy(out, from, ml);
            }
        }
    }
    for (int i = 0; i < 3; i++)
        if (!stream_done(&s[i])) return AER_E_CORRUPT;
    return pos == lit && bits_done(&x) ? AER_OK : AER_E_CORRUPT;
}
