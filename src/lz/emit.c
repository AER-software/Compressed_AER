/* Payload writer: canonical length-limited prefix codes and the mode choice per stream. */
#include "lz.h"
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *p, *end; uint64_t acc; unsigned have; } bitw;

/* Sizes are known before writing, so only the 8-byte store needs a bounds check. */
static inline void flush(bitw *w) {
    if (w->end - w->p >= 8) {
        uint64_t v = w->acc;
        for (int i = 0; i < 8; i++) w->p[i] = (uint8_t)(v >> 8 * i);
        unsigned n = w->have >> 3;
        w->p += n;
        w->acc >>= 8 * n;
        w->have &= 7;
    } else {
        for (; w->have >= 8; w->have -= 8, w->acc >>= 8) *w->p++ = (uint8_t)w->acc;
    }
}
static inline void put(bitw *w, uint32_t v, unsigned n) {
    w->acc |= (uint64_t)v << w->have;
    w->have += n;
}
static uint8_t *finish(bitw *w) {
    w->have += 7;           /* round up: the partial byte is padded with zeros */
    flush(w);
    return w->p;
}

static unsigned varint_size(uint64_t v) {
    unsigned n = 1;
    while (v >>= 7) n++;
    return n;
}
static uint8_t *put_varint(uint8_t *p, uint64_t v) {
    for (; v > 127; v >>= 7) *p++ = (uint8_t)(v | 128);
    *p++ = (uint8_t)v;
    return p;
}

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

/* Package-merge. The first 2m-2 items of the last list form the solution; walking back, the leaves
   taken from each list are always the rarest ones, and each adds one bit to its symbol. */
void lz_code_lengths(const uint32_t *count, unsigned n, uint8_t *len) {
    uint64_t leaf[256], prev[512], cur[512];
    uint8_t is_leaf[LZ_MAX_CODE][512];
    unsigned m = 0, nprev = 0;

    memset(len, 0, n);
    for (unsigned s = 0; s < n; s++)
        if (count[s]) leaf[m++] = (uint64_t)count[s] << 8 | s;   /* unique keys: a total order */
    qsort(leaf, m, sizeof leaf[0], cmp_u64);

    for (int l = 0; l < LZ_MAX_CODE; l++) {
        unsigned i = 0, j = 0, k = 0;
        while (i < m || j + 1 < nprev) {
            uint64_t pack = j + 1 < nprev ? prev[j] + prev[j + 1] : UINT64_MAX;
            int take_leaf = i < m && leaf[i] >> 8 <= pack;
            is_leaf[l][k] = (uint8_t)take_leaf;
            if (take_leaf) cur[k++] = leaf[i++] >> 8;
            else cur[k++] = pack, j += 2;
        }
        memcpy(prev, cur, k * sizeof cur[0]);
        nprev = k;
    }
    unsigned take = 2 * m - 2;
    for (int l = LZ_MAX_CODE - 1; l >= 0; l--) {
        unsigned leaves = 0;
        for (unsigned k = 0; k < take; k++) leaves += is_leaf[l][k];
        for (unsigned k = 0; k < leaves; k++) len[leaf[k] & 255]++;
        take = 2 * (take - leaves);
    }
}

/* Code-length table as nibbles. Returns the nibble count (at most one per symbol). */
static unsigned table_nibbles(const uint8_t *len, unsigned total, uint8_t *out) {
    unsigned k = 0;
    for (unsigned i = 0; i < total;) {
        unsigned run = 1, v = len[i];
        while (i + run < total && len[i + run] == v) run++;
        if (v == 0 && run >= 19) {
            out[k++] = 15;
            out[k++] = (uint8_t)((run - 19) >> 4);
            out[k++] = (run - 19) & 15;
        } else if ((v == 0 || (i > 0 && len[i - 1] == v)) && run >= 3) {
            if (run > 18) run = 18;
            out[k++] = v ? 13 : 14;
            out[k++] = (uint8_t)(run - 3);
        } else {
            out[k++] = (uint8_t)v;
            run = 1;
        }
        i += run;
    }
    return k;
}

static uint8_t *put_stream(uint8_t *p, const uint8_t *end, const uint8_t *sym, size_t n) {
    uint32_t count[4][256] = {{0}};
    uint8_t len[256], nib[256];
    size_t i = 0, room = (size_t)(end - p);
    if (n == 0) return p;

    for (; i + 4 <= n; i += 4)
        for (int k = 0; k < 4; k++) count[k][sym[i + k]]++;
    for (; i < n; i++) count[0][sym[i]]++;
    unsigned total = 0, distinct = 0;
    for (unsigned s = 0; s < 256; s++) {
        count[0][s] += count[1][s] + count[2][s] + count[3][s];
        if (count[0][s]) total = s + 1, distinct++;
    }
    if (distinct == 1) {
        if (room < 2) return NULL;
        *p++ = 1;
        *p++ = sym[0];
        return p;
    }

    lz_code_lengths(count[0], total, len);
    unsigned nibs = table_nibbles(len, total, nib);
    uint64_t nbits = 0;
    for (unsigned s = 0; s < total; s++) nbits += (uint64_t)count[0][s] * len[s];
    uint64_t nbytes = (nbits + 7) / 8;
    uint64_t coded = 2 + (nibs + 1) / 2 + varint_size(nbytes) + nbytes;
    if (coded >= 1 + (uint64_t)n) {
        if (room < 1 + n) return NULL;
        *p++ = 0;
        memcpy(p, sym, n);
        return p + n;
    }
    if (room < coded) return NULL;

    *p++ = 2;
    *p++ = (uint8_t)(total - 1);
    if (nibs & 1) nib[nibs] = 0;
    for (unsigned k = 0; k < nibs; k += 2) *p++ = (uint8_t)(nib[k] | nib[k + 1] << 4);
    p = put_varint(p, nbytes);

    uint16_t code[256];
    unsigned next = 0;
    for (unsigned l = 1; l <= LZ_MAX_CODE; l++, next <<= 1)
        for (unsigned s = 0; s < total; s++) {
            if (len[s] != l) continue;
            unsigned rev = 0;
            for (unsigned b = 0; b < l; b++) rev |= ((next >> b) & 1) << (l - 1 - b);
            code[s] = (uint16_t)rev;
            next++;
        }
    bitw w = {p, p + nbytes, 0, 0};
    for (i = 0; i + 4 <= n; i += 4) {
        for (int k = 0; k < 4; k++) put(&w, code[sym[i + k]], len[sym[i + k]]);
        flush(&w);
    }
    for (; i < n; i++) put(&w, code[sym[i]], len[sym[i]]);
    return finish(&w);
}

size_t lz_emit(const uint8_t *src, uint32_t n, const lz_seq *seq, uint32_t nseq,
               uint8_t *scratch, uint8_t *dst, size_t cap) {
    uint8_t *p = dst, *end = dst + cap;
    uint32_t pos = 0, nlit = 0;
    uint64_t nbits = 0;

    for (uint32_t i = 0; i < nseq; i++) {
        memcpy(scratch + nlit, src + pos, seq[i].ll);
        nlit += seq[i].ll;
        pos += seq[i].ll + seq[i].ml;
    }
    memcpy(scratch + nlit, src + pos, n - pos);
    nlit += n - pos;

    if (cap < varint_size(nseq) + varint_size(nlit)) return 0;
    p = put_varint(p, nseq);
    p = put_varint(p, nlit);
    if (!(p = put_stream(p, end, scratch, nlit))) return 0;
    for (int k = 0; k < 3; k++) {
        for (uint32_t i = 0; i < nseq; i++) {
            uint32_t v = k == 0 ? seq[i].ll : k == 1 ? seq[i].ml - LZ_MIN_MATCH : seq[i].ofv;
            unsigned s = lz_bucket(v);
            scratch[i] = (uint8_t)s;
            nbits += lz_bucket_bits(s);
        }
        if (!(p = put_stream(p, end, scratch, nseq))) return 0;
    }
    if ((nbits + 7) / 8 > (uint64_t)(end - p)) return 0;

    bitw w = {p, p + (nbits + 7) / 8, 0, 0};
    for (uint32_t i = 0; i < nseq; i++) {
        uint32_t v[3] = {seq[i].ll, seq[i].ml - LZ_MIN_MATCH, seq[i].ofv};
        for (int k = 0; k < 3; k++) {
            unsigned b = lz_bucket_bits(lz_bucket(v[k]));
            put(&w, v[k] & ((1u << b) - 1), b);
            flush(&w);
        }
    }
    return (size_t)(finish(&w) - dst);
}
