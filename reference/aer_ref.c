/* aer-ref: independent reference decoder for .aer frames, written from FORMAT.md only.
   Simple and slow on purpose. Usage: aer-ref [--max-output N] [FILE]
   Exit codes: 0 success, 1..8 the section 5 errors in order, 9 I/O error. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "xxh64.h"

typedef enum {
    OK, TRUNCATED, CORRUPT, CHECKSUM, UNSUPPORTED, OUTPUT_LIMIT, MEMORY_LIMIT, NOMEM, PARAM, IOERR
} err;

static const char *const err_name[] = {
    "OK", "TRUNCATED", "CORRUPT", "CHECKSUM", "UNSUPPORTED", "OUTPUT_LIMIT", "MEMORY_LIMIT", "NOMEM",
    "PARAM", "IO"
};

#define TRY(expr) do { err e_ = (expr); if (e_ != OK) return e_; } while (0)
#define REQUIRE(cond, error) do { if (!(cond)) return (error); } while (0)

/* ---------- input bytes and growing output ---------- */

typedef struct { const uint8_t *p; size_t n, pos; } input;
typedef struct { uint8_t *p; size_t n, cap; } bytes;

static err get_byte(input *in, uint8_t *b)
{
    REQUIRE(in->pos < in->n, TRUNCATED);
    *b = in->p[in->pos++];
    return OK;
}

/* Splits the next n bytes off as an input of their own. */
static err get_span(input *in, uint64_t n, input *span)
{
    REQUIRE(n <= in->n - in->pos, TRUNCATED);
    *span = (input){ in->p + in->pos, (size_t)n, 0 };
    in->pos += (size_t)n;
    return OK;
}

static err get_varint(input *in, uint64_t *out)
{
    uint64_t v = 0;
    for (int i = 0;; i++) {
        uint8_t b;
        TRY(get_byte(in, &b));
        REQUIRE(i < 9 || b <= 1, CORRUPT);   /* the tenth byte holds bit 63 only */
        REQUIRE(i == 0 || b != 0, CORRUPT);  /* not minimal */
        v |= (uint64_t)(b & 0x7F) << (7 * i);
        if (!(b & 0x80)) break;
    }
    *out = v;
    return OK;
}

static err reserve(bytes *b, uint64_t extra)
{
    REQUIRE(extra <= SIZE_MAX / 2 - b->n, NOMEM);
    size_t need = b->n + (size_t)extra;
    if (b->p && need <= b->cap) return OK;
    size_t cap = need < 256 ? 256 : need * 2;
    uint8_t *p = realloc(b->p, cap);
    REQUIRE(p, NOMEM);
    b->p = p;
    b->cap = cap;
    return OK;
}

/* ---------- section 3: bits and prefix codes ---------- */

typedef struct { const uint8_t *p; uint64_t nbits, pos; } bitinput;

static err get_bit(bitinput *b, unsigned *bit)
{
    REQUIRE(b->pos < b->nbits, CORRUPT);
    *bit = (b->p[b->pos / 8] >> (b->pos % 8)) & 1u;
    b->pos++;
    return OK;
}

static err get_field(bitinput *b, unsigned k, uint32_t *v)
{
    *v = 0;
    for (unsigned i = 0; i < k; i++) {
        unsigned bit;
        TRY(get_bit(b, &bit));
        *v |= (uint32_t)bit << i;
    }
    return OK;
}

/* Only zero padding, and less than one byte of it, may remain. */
static err bits_finished(bitinput *b)
{
    REQUIRE(b->nbits - b->pos < 8, CORRUPT);
    while (b->pos < b->nbits) {
        unsigned bit;
        TRY(get_bit(b, &bit));
        REQUIRE(bit == 0, CORRUPT);
    }
    return OK;
}

/* Bucket code: rebuilds the value from its symbol and its extra bits. */
static err get_bucket(bitinput *extra, unsigned sym, uint32_t *v)
{
    REQUIRE(sym <= 123, CORRUPT);
    if (sym < 16) {
        *v = sym;
        return OK;
    }
    unsigned n = 4 + (sym - 16) / 4, top2 = (sym - 16) % 4;
    uint32_t low;
    TRY(get_field(extra, n - 2, &low));
    *v = ((uint32_t)(4 + top2) << (n - 2)) | low;
    return OK;
}

typedef struct { input *in; int have_high; uint8_t byte; } nibbles;

static err get_nibble(nibbles *s, unsigned *v)
{
    if (s->have_high) {
        *v = s->byte >> 4;
    } else {
        TRY(get_byte(s->in, &s->byte));
        *v = s->byte & 15u;
    }
    s->have_high = !s->have_high;
    return OK;
}

/* Reads the table; len[] of absent symbols is 0. `largest` is the last symbol of the alphabet. */
static err get_code_lengths(input *in, unsigned largest, uint8_t len[256])
{
    uint8_t maxsym;
    TRY(get_byte(in, &maxsym));
    REQUIRE(maxsym <= largest, CORRUPT);
    memset(len, 0, 256);

    nibbles s = { in, 0, 0 };
    unsigned next = 0;                       /* next symbol without a length */
    while (next <= maxsym) {
        unsigned op, r, r2, run = 1, value = 0;
        TRY(get_nibble(&s, &op));
        if (op <= 12) {
            value = op;
        } else {
            TRY(get_nibble(&s, &r));
            if (op == 13) {
                REQUIRE(next > 0, CORRUPT);
                value = len[next - 1];
                run = r + 3;
            } else if (op == 14) {
                run = r + 3;
            } else {
                TRY(get_nibble(&s, &r2));
                run = 16 * r + r2 + 19;
            }
        }
        REQUIRE(run <= maxsym + 1u - next, CORRUPT);
        while (run-- > 0) len[next++] = (uint8_t)value;
    }
    if (s.have_high) {
        unsigned pad;
        TRY(get_nibble(&s, &pad));
        REQUIRE(pad == 0, CORRUPT);
    }
    REQUIRE(len[maxsym] != 0, CORRUPT);

    unsigned sum = 0;                        /* in units of 2^-12 */
    for (int i = 0; i < 256; i++)
        if (len[i]) sum += 1u << (12 - len[i]);
    REQUIRE(sum == 1u << 12, CORRUPT);
    return OK;
}

/* Canonical decoding, one bit at a time. Among codes of one length the values are consecutive and
   follow symbol order, so `code - first` indexes the symbols of that length. */
static err get_coded_symbol(bitinput *b, const uint8_t len[256], const unsigned count[13], uint8_t *sym)
{
    unsigned code = 0, first = 0;
    for (unsigned l = 1; l <= 12; l++) {
        unsigned bit;
        TRY(get_bit(b, &bit));
        code = code * 2 + bit;
        first *= 2;
        if (code - first < count[l]) {
            unsigned k = code - first;
            for (unsigned i = 0;; i++)
                if (len[i] == l && k-- == 0) {
                    *sym = (uint8_t)i;
                    return OK;
                }
        }
        first += count[l];
    }
    return CORRUPT;                          /* not reachable: the code is complete */
}

/* Reads `count` symbols of the alphabet 0..largest into out[], which has room for them. */
static err get_symbols(input *in, unsigned largest, size_t count, uint8_t *out)
{
    uint8_t mode, value;
    input span;
    if (count == 0) return OK;
    TRY(get_byte(in, &mode));
    switch (mode) {
    case 0:
        TRY(get_span(in, count, &span));
        memcpy(out, span.p, count);
        return OK;
    case 1:
        TRY(get_byte(in, &value));
        memset(out, value, count);
        return OK;
    case 2: {
        uint8_t len[256];
        unsigned ncodes[13] = { 0 };
        uint64_t nbytes;
        TRY(get_code_lengths(in, largest, len));
        for (int i = 0; i < 256; i++) ncodes[len[i]]++;
        TRY(get_varint(in, &nbytes));
        TRY(get_span(in, nbytes, &span));
        bitinput b = { span.p, (uint64_t)span.n * 8, 0 };
        for (size_t i = 0; i < count; i++) TRY(get_coded_symbol(&b, len, ncodes, &out[i]));
        return bits_finished(&b);
    }
    default:
        return CORRUPT;
    }
}

/* ---------- section 4: LZ payload ---------- */

/* Appends exactly raw_len bytes to out, which has room for them. out[lo..] is the usable history.
   sym has room for raw_len symbols. */
static err lz_payload(input *in, uint32_t raw_len, size_t lo, bytes *out, uint8_t *sym)
{
    uint64_t nseq, nlit;
    TRY(get_varint(in, &nseq));
    TRY(get_varint(in, &nlit));
    /* Every sequence makes at least 3 bytes and every literal makes one. */
    REQUIRE(nlit <= raw_len && nseq <= (raw_len - nlit) / 3, CORRUPT);

    uint8_t *lit = sym, *ll = lit + nlit, *ml = ll + nseq, *of = ml + nseq;
    TRY(get_symbols(in, 255, (size_t)nlit, lit));
    TRY(get_symbols(in, 123, (size_t)nseq, ll));
    TRY(get_symbols(in, 123, (size_t)nseq, ml));
    TRY(get_symbols(in, 123, (size_t)nseq, of));
    bitinput extra = { in->p + in->pos, (uint64_t)(in->n - in->pos) * 8, 0 };

    const size_t end = out->n + raw_len;
    size_t used = 0;                         /* literals */
    size_t recent[3] = { 1, 4, 8 };
    for (size_t i = 0; i < nseq; i++) {
        uint32_t run, match, offset;
        TRY(get_bucket(&extra, ll[i], &run));
        TRY(get_bucket(&extra, ml[i], &match));
        TRY(get_bucket(&extra, of[i], &offset));

        REQUIRE(run <= nlit - used && run <= end - out->n, CORRUPT);
        for (; run > 0; run--) out->p[out->n++] = lit[used++];

        size_t distance;
        unsigned slot;                       /* the entry that leaves its place */
        if (offset < 3) {
            slot = offset;
            distance = recent[slot];
        } else {
            slot = 2;
            distance = (size_t)offset - 2;
        }
        for (; slot > 0; slot--) recent[slot] = recent[slot - 1];
        recent[0] = distance;

        REQUIRE(distance <= out->n - lo, CORRUPT);
        REQUIRE((uint64_t)match + 3 <= end - out->n, CORRUPT);
        for (size_t k = (size_t)match + 3; k > 0; k--, out->n++) out->p[out->n] = out->p[out->n - distance];
    }
    TRY(bits_finished(&extra));
    REQUIRE(nlit - used == end - out->n, CORRUPT);
    while (used < nlit) out->p[out->n++] = lit[used++];
    return OK;
}

static err decode_lz(input *payload, uint32_t raw_len, size_t lo, bytes *out)
{
    uint8_t *sym = malloc(raw_len);
    REQUIRE(sym, NOMEM);
    err e = lz_payload(payload, raw_len, lo, out, sym);
    free(sym);
    return e == TRUNCATED ? CORRUPT : e;     /* the payload is complete, so running out is a defect */
}

/* ---------- sections 1 and 2: frame and blocks ---------- */

typedef struct {
    int has_size, has_checksum;
    unsigned wlog;
    uint64_t size;
} header;

static err get_header(input *in, uint64_t max_output, header *h)
{
    static const uint8_t magic[4] = { 0x41, 0x45, 0x52, 0x01 };
    size_t start = in->pos;
    uint8_t b;
    for (int i = 0; i < 4; i++) {
        TRY(get_byte(in, &b));
        REQUIRE(b == magic[i], UNSUPPORTED);
    }
    TRY(get_byte(in, &b));
    REQUIRE((b & 0xFC) == 0, UNSUPPORTED);
    h->has_size = b & 1;
    h->has_checksum = (b >> 1) & 1;
    TRY(get_byte(in, &b));
    REQUIRE(b >= 10 && b <= 30, CORRUPT);
    h->wlog = b;
    h->size = 0;
    if (h->has_size) {
        TRY(get_varint(in, &h->size));
        REQUIRE(h->size >> 63 == 0, CORRUPT);
        REQUIRE(h->size <= max_output, OUTPUT_LIMIT);
    }
    uint64_t hash = ref_xxh64(in->p + start, in->pos - start, 0);
    TRY(get_byte(in, &b));
    REQUIRE(b == (hash & 0xFF), CORRUPT);
    return OK;
}

/* Decodes one frame and appends its content to out. in->pos ends just after the frame. */
static err decode_frame(input *in, uint64_t max_output, bytes *out)
{
    header h;
    TRY(get_header(in, max_output, &h));
    const size_t window = (size_t)1 << h.wlog;
    const uint64_t block_max = window < (1u << 24) ? window : 1u << 24;
    size_t reset_at = 0;

    for (int first = 1, last = 0; !last; first = 0) {
        uint8_t tag, value;
        uint64_t raw_len, comp_len;
        input payload;

        TRY(get_byte(in, &tag));
        unsigned type = tag & 7;
        int reset = (tag >> 3) & 1;
        last = tag >> 7;
        REQUIRE(type <= 2, UNSUPPORTED);     /* type 3 is reserved until section 6 is written */
        REQUIRE(reset || !first, CORRUPT);
        REQUIRE((tag & 0x70) == 0, CORRUPT);

        TRY(get_varint(in, &raw_len));
        REQUIRE(raw_len <= block_max, CORRUPT);
        REQUIRE(raw_len > 0 || (type == 0 && last), CORRUPT);
        if (h.has_size) {
            REQUIRE(raw_len <= h.size - out->n, CORRUPT);
            REQUIRE(!last || raw_len == h.size - out->n, CORRUPT);
        }
        REQUIRE(raw_len <= max_output - out->n, OUTPUT_LIMIT);

        /* The limits of the block's history: section 2. */
        if (reset) reset_at = out->n;
        size_t lo = out->n - reset_at > window ? out->n - window : reset_at;

        switch (type) {
        case 0:
            TRY(get_span(in, raw_len, &payload));
            TRY(reserve(out, raw_len));
            if (raw_len) memcpy(out->p + out->n, payload.p, (size_t)raw_len);
            out->n += (size_t)raw_len;
            break;
        case 1:
            TRY(get_byte(in, &value));
            TRY(reserve(out, raw_len));
            memset(out->p + out->n, value, (size_t)raw_len);
            out->n += (size_t)raw_len;
            break;
        default:                             /* 2; a CM block (3) shares this framing */
            TRY(get_varint(in, &comp_len));
            REQUIRE(comp_len >= 1 && comp_len < raw_len, CORRUPT);
            TRY(get_span(in, comp_len, &payload));
            TRY(reserve(out, raw_len));
            TRY(decode_lz(&payload, (uint32_t)raw_len, lo, out));
            break;
        }
    }

    if (h.has_checksum) {
        input field;
        TRY(get_span(in, 4, &field));
        uint64_t hash = ref_xxh64(out->p, out->n, 0);
        REQUIRE(xxh_le(field.p, 4) == (hash & 0xFFFFFFFFu), CHECKSUM);
    }
    return OK;
}

/* ---------- command line ---------- */

#ifndef AER_REF_NO_MAIN
static err read_all(FILE *f, bytes *b)
{
    size_t got;
    do {
        TRY(reserve(b, 65536));
        got = fread(b->p + b->n, 1, 65536, f);
        b->n += got;
    } while (got > 0);
    return ferror(f) ? IOERR : OK;
}

static err run(int argc, char **argv, bytes *file, bytes *out)
{
    const char *path = NULL;
    uint64_t max_output = (uint64_t)1 << 32;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--max-output") == 0) {
            char *end;
            REQUIRE(++i < argc && argv[i][0] >= '0' && argv[i][0] <= '9', PARAM);
            max_output = strtoull(argv[i], &end, 10);
            REQUIRE(*end == 0, PARAM);
        } else {
            REQUIRE(!path && (argv[i][0] != '-' || argv[i][1] == 0), PARAM);
            path = argv[i];
        }
    }
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    FILE *f = path && strcmp(path, "-") != 0 ? fopen(path, "rb") : stdin;
    REQUIRE(f, IOERR);
    err e = read_all(f, file);
    if (f != stdin) fclose(f);
    TRY(e);

    input in = { file->p, file->n, 0 };
    TRY(decode_frame(&in, max_output, out));
    REQUIRE(in.pos == in.n, CORRUPT);        /* trailing bytes */
    REQUIRE(fwrite(out->p, 1, out->n, stdout) == out->n && fflush(stdout) == 0, IOERR);
    return OK;
}

int main(int argc, char **argv)
{
    if (!ref_xxh64_ok()) {
        fputs("XXH64 self-check failed\n", stderr);
        return 10;
    }
    bytes file = { 0 }, out = { 0 };
    err e = run(argc, argv, &file, &out);
    free(file.p);
    free(out.p);
    if (e != OK) fprintf(stderr, "%s\n", err_name[e]);
    return (int)e;
}
#endif
