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

/* ---------- section 6: context mixing ---------- */

/* Values a revision of the draft may change are gathered here and in cm_contexts. */
enum { CM_CONTEXTS = 20, CM_NUMBERS = 21, CM_FLAGS = 8, CM_MAX_S = 11, CM_ROW = 45, CM_STATES = 171, CM_DEEP = 512,
       CM_RESTART = 65536, CM_REALIGN = 24, CM_REACH = 32, CM_GATE = 1024,
       CM_RATE = 14, CM_RUN_MAX = 15 };
static const uint8_t cm_model[4][1 + CM_CONTEXTS] = {     /* N, then the contexts in order */
    { 4,  0, 2, 6, 11 },
    { 8,  0, 1, 3, 6, 8, 9, 10, 12 },
    { 12, 0, 1, 3, 4, 6, 7, 8, 9, 10, 12, 13, 17 },
    { 20, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 13, 14, 15, 16, 17, 18, 19, 20 },
};
static const uint8_t cm_fixed[CM_NUMBERS] = { [0] = 1, [1] = 1, [2] = 1, [6] = 1, [7] = 1 };   /* state maps */
static const int32_t cm_weight[5] = { 3700, 6000, 1400, 3700, 2000 };   /* contexts, then N .. N+3 */
static const uint8_t cm_run_limit[6] = { 40, 24, 9, 6, 5, 5 };
static const uint32_t G = 0x2F0B4C47u, H1 = 0x2C1B3C6Du, H2 = 0x297A2D39u, H3 = 0x9E3779B1u;

/* 6.2 fixed tables */
static uint16_t sq_table[2816 + 2816];       /* sq(x) at x + 2816 */
static int16_t st_table[4096];               /* st(p) at p >> 4 */
static uint8_t nx[256][2];
static uint16_t ip[256];

static int32_t clamp(int64_t x) { return x < -2816 ? -2816 : x > 2815 ? 2815 : (int32_t)x; }
static int32_t sq(int32_t x) { return sq_table[x + 2816]; }
static int32_t st(uint32_t p) { return st_table[p >> 4]; }

/* Builds the tables. Returns 1 if they match the check values of 6.10. */
static int cm_tables(void)
{
    uint64_t e = (uint64_t)1 << 30;
    const uint64_t one = (uint64_t)1 << 30;
    for (int i = 0; i <= 2816; i++) {
        uint32_t p = (uint32_t)((e * 65536 + (one + e) / 2) / (one + e));
        sq_table[2816 - i] = (uint16_t)p;
        if (i >= 1 && i <= 2815) sq_table[2816 + i] = (uint16_t)(65536 - p);
        e = (e * 4278222862u + ((uint64_t)1 << 31)) >> 32;
    }
    for (int32_t i = 0, x = -2816; i < 4096; i++) {
        while (x < 2815 && sq(x) < 16 * i + 8) x++;
        st_table[i] = (int16_t)x;
    }

    struct { unsigned n[2], last; } state[256] = { { { 0, 0 }, 0 } };
    unsigned known = 1;
    for (unsigned i = 0; i < known; i++) {
        ip[i] = (uint16_t)((6 * state[i].n[1] + 1) * 65536 / (6 * (state[i].n[0] + state[i].n[1]) + 2));
        for (unsigned y = 0; y < 2; y++) {
            unsigned c = state[i].n[y] + 1, o = state[i].n[1 - y];
            if (o > 2) o = 2 + (o > 3) + (o > 7) + (o > 12) + (o > 15) + (o > 31);
            unsigned m = c < o ? c : o;
            unsigned h = cm_run_limit[m < 5 ? m : 5];
            if (c > h) c = h;
            if (o > h) o = h;
            unsigned n0 = y ? o : c, n1 = y ? c : o, last = c && o ? y : 0, k = 0;
            while (k < known && (state[k].n[0] != n0 || state[k].n[1] != n1 || state[k].last != last)) k++;
            if (k == known) {
                if (known == 256) return 0;
                state[known].n[0] = n0;
                state[known].n[1] = n1;
                state[known++].last = last;
            }
            nx[i][y] = (uint8_t)k;
        }
    }

    uint64_t sum_sq = 0, sum_st = 0;
    for (int i = 0; i < 5632; i++) sum_sq += sq_table[i];
    for (int i = 0; i < 4096; i++) sum_st += (uint64_t)abs(st_table[i]);
    return sum_sq == 184516609 && sum_st == 1453477 && known == CM_STATES
        && ref_xxh64(&nx[0][0], 2 * CM_STATES, 0) == 0xbb9b299da12a9742u;
}

typedef struct cm cm;
struct cm {
    unsigned cfg, slot_bits, match_bits, n;  /* H, K, N */
    const uint8_t *contexts;

    /* Decides one binary event whose probability of 1 is p. Decoding is cm_decode; a test tool that knows
       the content can put an encoder here. It may look at bit, q, x1 and x2. */
    unsigned (*decide)(cm *, uint32_t p);
    void *user;
    int bit;                                 /* 0..7 in a mixed byte, -1 for the flag */
    uint32_t x1, x2, x;                      /* 6.3 */
    input code;
    unsigned missing;                        /* V */
    int ruled_out;                           /* a byte its flag had excluded was decoded (6.7) */

    /* Positions. out is the content, `at` indexes it. */
    const uint8_t *out;
    size_t at, start, lo;                    /* current byte, byte of position 1, lo of section 2 */

    /* 6.5 */
    uint32_t hs, hl, c4, c8, first, col, word, word1, punct, lprev, lstart;
    uint32_t fp, num, cmp, skel, quoted, str, key, tf[1 << 14];

    /* 6.6 */
    uint32_t mp, ml, ms, cool, rl, *ts, *tl;
    uint32_t fd[65536];
    uint16_t f0[256], f1[8192], fx[6][1 << 18];
    int32_t fw[8 * 1024][CM_FLAGS];

    /* 6.7 and 6.8 */
    int q;                                   /* expected byte, -1 for none */
    uint8_t (*slots)[16];
    struct { uint8_t byte, run, check; } rt[65536];
    uint16_t sm[CM_CONTEXTS][256];
    int32_t w0[16 * 256][CM_CONTEXTS + 4], w1[46 * 8][CM_CONTEXTS + 4], w2[512 * 8][CM_CONTEXTS + 4],
            w3[4 * 4 * (CM_CONTEXTS + 1) * 8][CM_CONTEXTS + 4], v[256][4];
    uint16_t a2[65536][CM_ROW], o1[65536];
    uint32_t mb[4096], rp[3 * 16 * 8];
};

/* 6.3 */
static uint32_t cm_code_byte(cm *m)
{
    if (m->code.pos < m->code.n) return m->code.p[m->code.pos++];
    m->missing++;
    return 0;
}

static unsigned cm_decode(cm *m, uint32_t p)
{
    uint32_t mid = m->x1 + (uint32_t)(((uint64_t)(m->x2 - m->x1) * p) >> 16);
    unsigned y = m->x <= mid;
    if (y) m->x2 = mid;
    else m->x1 = mid + 1;
    while (m->x1 >> 24 == m->x2 >> 24) {
        m->x1 <<= 8;
        m->x2 = m->x2 << 8 | 255;
        m->x = m->x << 8 | cm_code_byte(m);
    }
    return y;
}

/* The smallest k and t that end a block's code. */
static unsigned cm_final(const cm *m, uint32_t *t)
{
    for (unsigned k = 0;; k++) {
        uint64_t unit = (uint64_t)1 << (32 - 8 * k);
        uint64_t v = (m->x1 + unit - 1) / unit * unit;
        if (v <= m->x2) {                    /* always true for k = 4 */
            *t = (uint32_t)v;
            return k;
        }
    }
}

/* 6.4 */
static void shift(uint16_t *s, unsigned y, int r) { *s = (uint16_t)(*s + (((y ? 65535 : 0) - *s) >> r)); }

static void count(uint32_t *v, unsigned y)
{
    int64_t p = *v >> 10;
    uint32_t n = *v & 1023;
    p += ((((int64_t)y << 22) - p) * (int64_t)((1u << 17) / (2 * n + 3))) >> 16;
    *v = (uint32_t)p << 10 | (n < 1023 ? n + 1 : 1023);
}

static int32_t dot(const int32_t *x, const int32_t *w, unsigned n)
{
    int64_t sum = 0;
    for (unsigned i = 0; i < n; i++) sum += (int64_t)x[i] * w[i];
    return clamp(sum >> 14);
}

static void train(const int32_t *x, int32_t *w, unsigned n, int32_t e)
{
    for (unsigned i = 0; i < n; i++) {
        int64_t v = w[i] + (((int64_t)x[i] * e + (1 << 14)) >> 15);
        w[i] = v < -32768 ? -32768 : v > 32767 ? 32767 : (int32_t)v;
    }
}

/* 6.1 positions, modulo 2^32. A position before the state's first byte is reachable if lo is. */
static uint32_t cm_position(const cm *m) { return (uint32_t)(m->at - m->start) + 1; }

static int visible(const cm *m, uint32_t p)
{
    uint32_t back = cm_position(m) - p;
    return back >= 1 && back <= m->at - m->lo;
}
static uint8_t cm_at(const cm *m, uint32_t p) { return m->out[m->at - (uint32_t)(cm_position(m) - p)]; }

/* 6.5 */
static int is_digit(uint32_t c) { return c >= '0' && c <= '9'; }
static int is_word(uint32_t c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || is_digit(c) || c == '_' || c >= 128;
}

static void cm_field(cm *m, uint8_t c)
{
    if (c == '"') {
        m->quoted = 1 - m->quoted;
        if (m->quoted) m->str = 0;
    } else if (m->quoted) {
        m->str = (m->str + c + 1) * G;
    } else if (c == ':') {
        m->key = m->str;
    }

    if (is_digit(c) || (m->num > 0 && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))) {
        if (m->fp != 0) {
            uint8_t old = cm_at(m, m->fp);
            if (m->cmp == 0) m->cmp = c > old ? 1 : c < old ? 2 : 0;
            m->fp++;
        }
        if (m->num == 0) m->skel = (m->skel + 49) * G;
        m->num++;
        return;
    }
    m->num = m->cmp = 0;
    m->skel = (m->skel + c + 1) * G;
    if (c == 10) m->skel = m->quoted = m->str = m->key = 0;
    if (is_word(c)) {
        m->fp = m->fp != 0 && cm_at(m, m->fp) == c ? m->fp + 1 : 0;
    } else {
        uint32_t *entry = &m->tf[(m->skel * H3) >> 18], e = *entry, next = cm_position(m) + 1;
        *entry = next;
        /* visible before A + 1: byte A itself, or visible before A */
        m->fp = e != 0 && (e == next - 1 || visible(m, e)) ? e : 0;
    }
}

static void cm_history(cm *m, uint8_t c)
{
    m->hs = m->hs * (G << 6) + c + 1;
    m->hl = m->hl * (G << 2) + c + 1;
    m->c8 = m->c8 << 8 | m->c4 >> 24;
    m->c4 = m->c4 << 8 | c;
    if (m->col < 4) m->first = m->first << 8 | c;
    m->col++;
    if (is_word(c)) {
        m->word = (m->word + c + 1) * G;
    } else {
        if (m->word != 0) {
            m->word1 = m->word;
            m->word = 0;
        }
        m->punct = (m->punct + c + 1) * 0x3D4D51CBu;
        if (c == 10) {
            m->lprev = m->lstart;
            m->lstart = cm_position(m) + 1;
            m->col = m->punct = m->first = 0;
        }
    }
    cm_field(m, c);
}

/* The byte at the field pointer, 256 for none, and the field state. */
static uint32_t cm_old(const cm *m) { return m->fp != 0 ? cm_at(m, m->fp) : 256; }
static uint32_t cm_field_state(const cm *m)
{
    if (m->num > 0) return m->cmp > 0 ? 2 : 1;
    return is_digit(cm_old(m)) ? 3 : 0;
}

/* 6.6 step 2. How many bytes before the current one are like those before p, up to `most`. */
static uint32_t cm_same(const cm *m, uint32_t p, uint32_t most)
{
    uint32_t a = cm_position(m), n = 0;
    while (n < most && visible(m, p - n - 1) && cm_at(m, a - n - 1) == cm_at(m, p - n - 1)) n++;
    return n;
}

static void cm_try(cm *m, uint32_t p, unsigned least)
{
    if (p == 0 || p == m->mp || !visible(m, p)) return;
    uint32_t n = cm_same(m, p, 64);
    if (n >= least && n > m->ml) {
        m->mp = p;
        m->ml = n;
        m->ms = 0;
    }
}

/* After a miss: looks for the old text a few bytes before or after the match position. */
static void cm_realign(cm *m)
{
    const uint32_t back = cm_position(m) - m->mp, after_lo = (uint32_t)(m->at - m->lo) - back;
    if (after_lo < CM_REACH + 4 || back <= CM_REACH) return;
    for (uint32_t d = 1; d <= CM_REACH; d++)
        for (int side = 0; side < 2; side++) {
            uint32_t p = side == 0 ? m->mp + d : m->mp - d;
            if (cm_same(m, p, 4) == 4) {
                m->mp = p;
                m->ml = p != 0 ? cm_same(m, p, 32) : 0;    /* position 0 means no match */
                m->ms = 2;
                return;
            }
        }
}

static uint32_t cm_bucket(uint32_t n)
{
    if (n < 16) return n;
    if (n < 32) return 16 + ((n - 16) >> 2);
    unsigned l = 5;
    while (n >> (l + 1)) l++;
    uint32_t b = 10 + 2 * l + ((n >> (l - 1)) & 1);
    return b < 31 ? b : 31;
}

/* 6.7 */
static uint32_t cm_mix(uint32_t h)
{
    h ^= h >> 15;
    h *= H3;
    return h ^ (h >> 13);
}

static void cm_contexts(const cm *m, uint32_t v[CM_NUMBERS], uint32_t u[CM_NUMBERS])
{
    const uint32_t c4 = m->c4, c8 = m->c8, c1 = c4 & 255, word = m->word, word1 = m->word1;
    const uint32_t up = m->lprev + m->col, col = m->col < 255 ? m->col : 255;
    uint32_t above = 0, above1 = 0;
    if (m->lprev != 0 && m->lstart - m->lprev > m->col && visible(m, up)) above = cm_at(m, up);
    if (above != 0 && visible(m, up + 1)) above1 = cm_at(m, up + 1);

    const uint32_t q = m->q >= 0 ? (uint32_t)m->q : 256, o = cm_old(m), fs = cm_field_state(m);
    const uint32_t o1 = m->fp != 0 && visible(m, m->fp + 1) ? cm_at(m, m->fp + 1) : 0;
    const uint32_t dv = o << 8 | o1, du = 1u << 31 | m->cmp << 8 | (m->num > 0);

    const uint32_t pair[CM_NUMBERS][2] = {
        /*  0 */ { c4 & 0xffff, 0 },
        /*  1 */ { c4 & 0xffffff, 0 },
        /*  2 */ { word, c1 },
        /*  3 */ { fs != 0 ? dv : m->key, fs != 0 ? du : word * 3 + c1 },
        /*  4 */ { above << 16 | col, 0 },
        /*  5 */ { above << 8 | c1, above1 },
        /*  6 */ { c4, 0 },
        /*  7 */ { c4, c8 & 0xffff },
        /*  8 */ { word * 3 + word1, c1 },
        /*  9 */ { m->punct, c1 | above << 8 },
        /* 10 */ { q << 8 | c1, m->ms },
        /* 11 */ { fs != 0 ? dv : m->punct, fs != 0 ? du : c1 | above << 8 },
        /* 12 */ { m->first, word * 3 + c1 },
        /* 13 */ { m->num, is_digit(c1) ? c1 : 0 },
        /* 14 */ { 0, 0 },
        /* 15 */ { c4 & 0xff00ff00u, 0 },
        /* 16 */ { above << 24 | (c4 & 0xffff), above1 },
        /* 17 */ { m->punct, word },
        /* 18 */ { dv, du },
        /* 19 */ { m->key, m->str },
        /* 20 */ { o << 16 | q, m->cmp },
    };
    for (int i = 0; i < CM_NUMBERS; i++) {
        v[i] = pair[i][0];
        u[i] = pair[i][1];
    }
}

static uint8_t *cm_find(cm *m, uint32_t h)
{
    uint8_t (*line)[16] = m->slots + 4 * (size_t)((h >> 10) & ((1u << (m->slot_bits - 6)) - 1));
    const uint8_t check = h & 255;
    const unsigned f = (h >> 8) & 3;
    unsigned best = f;
    for (unsigned i = 0; i < 4; i++)
        if (line[f ^ i][0] == check) return line[f ^ i];
    for (unsigned i = 1; i < 4; i++)
        if (line[f ^ i][1] < line[best][1]) best = f ^ i;
    memset(line[best], 0, 16);
    line[best][0] = check;
    return line[best];
}

static uint32_t cm_class(uint32_t c)
{
    if (c == 10) return 0;
    if (c <= 32) return 1;
    if (c >= '0' && c <= '9') return 2;
    if (c >= 'a' && c <= 'z') return 3;
    if (c >= 'A' && c <= 'Z') return 4;
    if (c >= 128) return 5;
    return c == '"' || c == '\'' || c == '_' ? 6 : 7;
}

/* Whether the bits decoded so far, c0, are the leading b bits of `byte`. */
static int cm_leads(uint32_t c0, uint32_t byte, int b) { return (byte | 256) >> (8 - b) == c0; }

/* 6.7 and 6.8: decodes one byte with the mixer. */
static uint8_t cm_mixed_byte(cm *m, uint32_t R, uint32_t Q)
{
    const unsigned N = m->n;
    const int q = m->q;
    const uint32_t c1 = m->c4 & 255, fs = cm_field_state(m);

    const uint32_t t = cm_mix(m->word * H1 + (m->c4 & 0xffff) * H2);
    const uint32_t rb = m->rt[t >> 16].byte, rn = m->rt[t >> 16].check == (t & 15) ? m->rt[t >> 16].run : 0;
    const uint32_t same = q < 0 ? 0 : rb == (uint32_t)q ? 1 : 2;     /* u */

    const uint32_t k1 = cm_class(c1), k2 = cm_class((m->c4 >> 8) & 255), k3 = cm_class((m->c4 >> 16) & 255);
    const uint32_t E0 = 8 * m->quoted + k1;
    const uint32_t E2 = 256u * (k3 >= 2 && k3 <= 5) + 32 * k1 + 4 * k2 + (m->ml > 0) + (m->ml > 11) + (m->ml > 31);
    const uint32_t E3 = 21 * (4 * (rn > 0 ? 1 + same : 0) + fs);     /* without seen */

    uint32_t v[CM_NUMBERS], u[CM_NUMBERS], hash[CM_CONTEXTS], P[CM_CONTEXTS], c0 = 1, node = 1, seen = 0;
    uint8_t *slot[CM_CONTEXTS], s[CM_CONTEXTS];
    cm_contexts(m, v, u);
    for (unsigned j = 0; j < N; j++) {
        uint32_t i = m->contexts[j];
        hash[j] = cm_mix(v[i] * H1 + (u[i] + i * 0x01000193u) * H2);
    }

    for (int b = 0; b < 8; b++) {
        if (b == 0 || b == 4) {
            seen = 0;
            node = 1;
            for (unsigned j = 0; j < N; j++) {
                uint32_t h = hash[j];
                if (b == 4) {
                    uint32_t h2 = cm_mix(h + c0 * H3);
                    h = m->contexts[j] < 4 || m->cfg >> 4 == 3 ? h2 : ((h ^ 1024) & ~1023u) | (h2 & 1023);
                }
                slot[j] = cm_find(m, h);
                seen += slot[j][1] != 0;
            }
            for (unsigned j = 0; j < N; j++) {
                s[j] = slot[j][1];
                P[j] = m->sm[j][s[j]];
            }
        }

        /* 1 */
        const int expected = q >= 0 && cm_leads(c0, (uint32_t)q, b);
        const unsigned eb = expected ? ((unsigned)q >> (7 - b)) & 1 : 0;
        uint32_t *Z = &m->mb[8 * R + (unsigned)b];
        const int32_t a = st(*Z >> 16);
        const int run_expected = rn > 0 && cm_leads(c0, rb, b);
        const unsigned nb = run_expected ? (rb >> (7 - b)) & 1 : 0;
        uint32_t *Y = &m->rp[8 * (16 * same + rn) + (unsigned)b];
        const int32_t a_run = st(*Y >> 16);
        int32_t x[CM_CONTEXTS + 4], o[4];
        for (unsigned j = 0; j < N; j++) x[j] = st(P[j]);
        x[N] = !expected ? 0 : eb ? a : -a;
        x[N + 1] = !run_expected ? 0 : nb ? a_run : -a_run;
        uint16_t *order1 = &m->o1[c1 << 8 | c0];
        x[N + 2] = st(*order1);
        x[N + 3] = 256;

        /* 2 */
        int32_t *row[4] = { m->w0[256 * E0 + c0], m->w1[8 * (expected ? Q : 0) + (unsigned)b],
                            m->w2[8 * E2 + (unsigned)b], m->w3[8 * (E3 + seen) + (unsigned)b] };
        for (int k = 0; k < 4; k++) o[k] = dot(x, row[k], N + 4);
        const int32_t g = dot(o, m->v[c0], 4), pf = sq(g);

        /* 3 */
        const uint32_t E = expected ? ((uint32_t)q + 1) & 255 : 0;
        const uint32_t pos = (uint32_t)(g + 2816), i = pos >> 7, f = pos & 127;
        uint16_t *map = m->a2[E << 8 | c0];
        const uint32_t p2 = (map[i] * (128 - f) + map[i + 1] * f) >> 7;

        /* 4 */
        m->bit = b;
        const unsigned y = m->decide(m, ((uint32_t)pf + 3 * p2 + 2) >> 2);

        /* 5, after reading ahead: contexts may share slots, so the order matters */
        uint8_t s_next[CM_CONTEXTS] = { 0 };
        uint32_t P_next[CM_CONTEXTS] = { 0 };
        const uint32_t node_next = node * 2 + y;
        if (b != 3 && b != 7)
            for (unsigned j = 0; j < N; j++) {
                s_next[j] = slot[j][node_next];
                P_next[j] = m->sm[j][s_next[j]];
            }
        const int32_t miss = (int32_t)(y << 16) - pf;
        if (abs(miss) > CM_GATE) {
            for (int k = 0; k < 4; k++) train(x, row[k], N + 4, (((int32_t)(y << 16) - sq(o[k])) * CM_RATE) >> 5);
            train(o, m->v[c0], 4, (miss * 2) >> 5);
        }
        shift(&map[i + (f >> 6)], y, 6);
        for (unsigned j = 0; j < N; j++) {
            if (!cm_fixed[m->contexts[j]]) {
                uint16_t updated = (uint16_t)P[j];
                shift(&updated, y, 7);
                m->sm[j][s[j]] = updated;
            }
            slot[j][node] = nx[s[j]][y];
        }
        shift(order1, y, 6);
        if (expected) count(Z, y == eb);
        if (run_expected) count(Y, y == nb);

        memcpy(s, s_next, sizeof s);
        memcpy(P, P_next, sizeof P);
        node = node_next;
        c0 = c0 * 2 + y;
    }
    const uint8_t c = (uint8_t)c0;
    m->rt[t >> 16].run = rn == 0 || rb != c ? 1 : rn < CM_RUN_MAX ? (uint8_t)(rn + 1) : CM_RUN_MAX;
    m->rt[t >> 16].byte = c;
    m->rt[t >> 16].check = t & 15;
    return c;
}

/* 6.6: one byte of content. */
static uint8_t cm_byte(cm *m, uint32_t thr)
{
    const uint32_t A = cm_position(m), c1 = m->c4 & 255;
    const int deep = m->ml >= CM_DEEP;                           /* 1 */

    uint32_t *ts = &m->ts[m->hs >> (32 - m->match_bits)], *tl = &m->tl[m->hl >> (32 - m->match_bits)];
    if (m->ml < 16) cm_try(m, *tl, 14);                          /* 2 */
    if (m->ml < 16) cm_try(m, *ts, 6);
    *ts = *tl = A;
    if (m->rl > 0) {
        m->rl--;
        if (m->ml < 4 && m->mp != 0) cm_realign(m);
    }

    uint8_t c;
    if (m->mp == 0) {                                            /* 3 */
        m->q = -1;
        c = cm_mixed_byte(m, 0, 0);
    } else {
        const uint8_t q = cm_at(m, m->mp);
        const uint32_t B = cm_bucket(m->ml), miss = 256 | m->ms << 5 | B;
        uint16_t *F[CM_FLAGS] = { 0 };
        int32_t x[CM_FLAGS] = { 0 }, p = 0;
        const uint32_t o = cm_old(m);
        const uint32_t D = 16u * is_word(q) + 8u * is_word(c1) + 4u * (o != 256 && o != q) + cm_field_state(m);
        const uint32_t col = m->col;
        const uint32_t CB = col < 32 ? col >> 3 : col < 64 ? 4 : col < 128 ? 5 : col < 256 ? 6 : 7;
        int32_t *weights = m->fw[32 * (32 * CB + D) + B];
        unsigned hit = 1;                    /* the flag; stays 1 if none is decoded */
        m->q = q;
        m->bit = -1;
        if (deep) {                                              /* 4a */
            uint32_t *f = &m->fd[(uint32_t)q << 8 | c1];
            p = (int32_t)(*f >> 16);
            if (p < 65535) p++;
            hit = m->decide(m, (uint32_t)p);
            count(f, hit);
            c = hit ? q : cm_mixed_byte(m, miss, 1);
        } else {                                                 /* 4b */
            const uint32_t v[6] = { m->c4 << 16, m->word, m->c4, m->punct, m->c4 << 8,
                                    o | (m->col < 255 ? m->col : 255) << 9 | m->cmp << 20 };
            F[0] = &m->f0[m->ms << 5 | B];
            F[1] = &m->f1[B << 8 | q];
            for (int i = 0; i < 6; i++) F[2 + i] = &m->fx[i][(v[i] * H1 + q * H2) >> 14];
            for (int i = 0; i < CM_FLAGS; i++) x[i] = st(*F[i]);
            const int32_t sf = dot(x, weights, CM_FLAGS);
            p = sq(sf);
            if ((uint32_t)p >= 256 * thr) {
                hit = m->decide(m, (uint32_t)p);
                c = hit ? q : cm_mixed_byte(m, miss, 1);
            } else {
                const uint32_t level = (uint32_t)(sf + 2816);
                c = cm_mixed_byte(m, level >> 5, 2 + (level >> 7));
            }
        }

        if (!hit && c == q) m->ruled_out = 1;
        hit = c == q;                                            /* 5 */
        if (!deep) {
            for (int i = 0; i < CM_FLAGS; i++) shift(F[i], hit, i < 2 ? 6 : 4);
            train(x, weights, CM_FLAGS, (((int32_t)(hit << 16) - p) * 6) >> 5);
        }
        m->mp++;
        if (hit) {
            if (m->ml < 65535) m->ml++;
            if (m->cool > 0) {
                m->cool--;
            } else if (m->ms > 0) {
                m->ms--;
                m->cool = 16;
            }
        } else {
            if (m->ml >= 6) m->rl = CM_REALIGN;
            m->ml = 0;
            m->cool = 16;
            if (m->ms < 7) m->ms++;
        }
        if (m->mp == 0) m->ml = 0;
    }
    cm_history(m, c);                                            /* 6 */
    return c;
}

static void cm_free(cm *m)
{
    if (!m) return;
    free(m->slots);
    free(m->ts);
    free(m->tl);
    free(m);
}

/* 6.9. The model starts at content byte `start`. Returns NULL if memory runs out. */
static cm *cm_new(unsigned cfg, size_t start)
{
    cm *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->cfg = cfg;
    m->start = start;
    m->contexts = &cm_model[cfg >> 4][1];
    m->n = cm_model[cfg >> 4][0];
    m->slot_bits = 16 + (cfg & 15);
    m->match_bits = m->slot_bits <= 24 ? m->slot_bits - 2 : 22;
    m->decide = cm_decode;
    m->slots = calloc((size_t)1 << (m->slot_bits - 4), 16);
    m->ts = calloc((size_t)1 << m->match_bits, 4);
    m->tl = calloc((size_t)1 << m->match_bits, 4);
    if (!m->slots || !m->ts || !m->tl) {
        cm_free(m);
        return NULL;
    }
#define FILL(array, value) \
    for (size_t i_ = 0; i_ < sizeof(array) / sizeof *(array); i_++) (array)[i_] = (value)
    for (int j = 0; j < CM_CONTEXTS; j++) memcpy(m->sm[j], ip, sizeof ip);
    for (unsigned i = 0; i < m->n + 4; i++) {
        const int32_t w = cm_weight[i < m->n ? 0 : 1 + i - m->n];
        for (size_t r = 0; r < sizeof m->w0 / sizeof *m->w0; r++) m->w0[r][i] = w;
        for (size_t r = 0; r < sizeof m->w1 / sizeof *m->w1; r++) m->w1[r][i] = w;
        for (size_t r = 0; r < sizeof m->w2 / sizeof *m->w2; r++) m->w2[r][i] = w;
        for (size_t r = 0; r < sizeof m->w3 / sizeof *m->w3; r++) m->w3[r][i] = w;
    }
    for (int r = 0; r < 256; r++) FILL(m->v[r], 4096);
    for (int r = 0; r < 65536; r++)
        for (int j = 0; j < CM_ROW; j++) m->a2[r][j] = (uint16_t)sq(j < 44 ? 128 * (j - 22) : 2815);
    FILL(m->mb, 0x80000000u);
    FILL(m->rp, 0xc0000000u);
    FILL(m->o1, 0x8000);
    FILL(m->fd, 0xff000000u);
    FILL(m->f0, 0xc000);
    FILL(m->f1, 0xf000);
    for (int i = 0; i < 6; i++) FILL(m->fx[i], 0xd000);
    for (int r = 0; r < 8 * 1024; r++)
        for (int i = 0; i < CM_FLAGS; i++) m->fw[r][i] = i == 0 ? 8192 : 2340;
#undef FILL
    return m;
}

/* Makes the model ready for a block whose first byte is content byte `at`. */
static void cm_start_block(cm *m, const uint8_t *content, size_t at, size_t lo)
{
    m->out = content;
    m->at = at;
    m->lo = lo;
    m->x1 = 0;
    m->x2 = 0xFFFFFFFFu;
    if (m->mp != 0 && !visible(m, m->mp)) m->mp = m->ml = 0;
    if (m->fp != 0 && !visible(m, m->fp)) m->fp = 0;
}

/* A new state may not begin before content byte *earliest (6.1, restart distance). */
static err decode_cm(input *payload, uint32_t raw_len, size_t lo, bytes *out, cm **state, uint64_t *earliest)
{
    REQUIRE(payload->n >= 2, CORRUPT);
    const unsigned cfg = payload->p[0], thr = payload->p[1];
    REQUIRE((cfg & 15) <= CM_MAX_S && cfg >> 6 == 0, CORRUPT);
    REQUIRE(!*state || (*state)->cfg == cfg, CORRUPT);
    if (!*state) {
        REQUIRE(out->n >= *earliest, CORRUPT);
        *earliest = (uint64_t)out->n + CM_RESTART;
        *state = cm_new(cfg, out->n);
    }
    REQUIRE(*state, NOMEM);

    cm *m = *state;
    cm_start_block(m, out->p, out->n, lo);
    m->code = (input){ payload->p, payload->n, 2 };
    m->missing = 0;
    for (int i = 0; i < 4; i++) m->x = m->x << 8 | cm_code_byte(m);
    for (uint32_t i = 0; i < raw_len; i++, m->at++) {
        out->p[out->n++] = cm_byte(m, thr);
        REQUIRE(!m->ruled_out, CORRUPT);
        REQUIRE(m->missing <= 4, CORRUPT);   /* V only grows, and V = 4 - k is needed */
    }
    uint32_t t;
    unsigned k = cm_final(m, &t);
    REQUIRE(m->code.pos == m->code.n && m->missing == 4 - k && m->x == t, CORRUPT);
    return OK;
}

/* ---------- section 7: nibble coder ---------- */

typedef struct { uint16_t c[16]; } nibmodel;
typedef struct { nibmodel *a, *b; } nibpair;
typedef struct { const uint8_t *p; size_t n, pos; uint32_t x[4]; int ra, rb, bad; } nibstream;

static void nib_reset(void *models, size_t size)
{
    nibmodel *m = models;
    for (size_t k = 0; k < size / sizeof *m; k++)
        for (unsigned i = 0; i < 16; i++) m[k].c[i] = (uint16_t)(2048 * i);
}
static err nib_start(nibstream *s, const uint8_t *p, size_t n, int ra, int rb)
{
    REQUIRE(n >= 16, CORRUPT);
    *s = (nibstream){ .p = p, .n = n, .pos = 16, .ra = ra, .rb = rb };
    for (int j = 0; j < 4; j++) s->x[j] = (uint32_t)xxh_le(p + 4 * j, 4);
    return OK;
}
static err nib_end(const nibstream *s)
{
    REQUIRE(!s->bad && s->pos == s->n, CORRUPT);
    for (int j = 0; j < 4; j++) REQUIRE(s->x[j] == 65536, CORRUPT);
    return OK;
}
static uint16_t nib_toward(uint16_t c, int target, int rate) { return (uint16_t)(c + ((target - c) >> rate)); }
/* Decodes with copies of the models; the caller stores them. */
static unsigned nib_symbol(nibstream *k, unsigned lane, nibmodel *a, nibmodel *b)
{
    uint32_t m[17], x = k->x[lane], v = x & 32767;
    for (int i = 0; i < 16; i++) m[i] = (uint32_t)(a->c[i] + b->c[i]) >> 1;
    m[16] = 32768;
    unsigned s = 0;
    while (s < 15 && m[s + 1] <= v) s++;
    x = (m[s + 1] - m[s]) * (x >> 15) + v - m[s];
    if (x < 65536) {
        uint32_t word = 0;
        if (k->n - k->pos < 2) k->bad = 1;
        else { word = (uint32_t)xxh_le(k->p + k->pos, 2); k->pos += 2; }
        x = x << 16 | word;
    }
    k->x[lane] = x;
    for (unsigned i = 0; i < 16; i++) {
        int t = i <= s ? 12 * (int)i : 32768 - 12 * (16 - (int)i);
        a->c[i] = nib_toward(a->c[i], t, k->ra);
        b->c[i] = nib_toward(b->c[i], t, k->rb);
    }
    return s;
}
static unsigned nib_one(nibstream *k, unsigned lane, nibmodel m[2]) { return nib_symbol(k, lane, &m[0], &m[1]); }
static void nib_lanes(nibstream *k, unsigned n, const nibpair *m, unsigned *s)
{
    nibmodel a[4], b[4];
    for (unsigned j = 0; j < n; j++) { a[j] = *m[j].a; b[j] = *m[j].b; }
    for (unsigned j = 0; j < n; j++) s[j] = nib_symbol(k, j, &a[j], &b[j]);
    for (unsigned j = 0; j < n; j++) { *m[j].a = a[j]; *m[j].b = b[j]; }
}
static uint32_t list_rows(uint32_t n) { return (n + 3) / 4; }
static unsigned list_lanes(uint32_t n, uint32_t w, uint32_t row)
{
    unsigned j = 0;
    while (j < 4 && (uint64_t)j * w + row < n) j++;
    return j;
}

/* ---------- section 8: LZA ---------- */

typedef struct {
    nibmodel len[4][16], len2[16], off[2][4][2], off2[16], ml[8][16], ml2[2][16];
    nibmodel lx[4][6][2], mx[4][6][2], small[2][2], top[31][2], low[31][2];
    nibmodel hi[260], hi2[4][17], lo[260][16], lo2[16][17][4];
} lza_models;
typedef struct { uint8_t L, O, M; uint32_t ll, ml, d; } lza_step;

static uint32_t lza_length(nibstream *k, unsigned c, nibmodel m[4][6][2])
{
    static const uint32_t base[4] = { 12, 28, 284, 65820 };
    static const unsigned nibbles[4] = { 1, 2, 4, 6 };
    if (c < 12) return c;
    uint32_t v = 0;
    for (unsigned i = nibbles[c - 12]; i > 0; i--) v = 16 * v + nib_one(k, (i - 1) % 4, m[c - 12][i - 1]);
    return base[c - 12] + v;
}
static err lza_distance(nibstream *k, bitinput *extra, lza_models *m, unsigned O, unsigned *t, uint32_t R[3], uint32_t *d)
{
    uint32_t r, bits;
    if (O < 3) {
        *d = R[O];
        for (unsigned i = O; i > 0; i--) R[i] = R[i - 1];
        R[0] = *d;
        return OK;
    }
    unsigned e = O == 3 ? nib_one(k, 0, m->small[0]) : O == 15 ? 19 + nib_one(k, 0, m->small[1]) : O + 4;
    REQUIRE(O != 3 || e <= 7, CORRUPT);
    REQUIRE(e <= 30, CORRUPT);
    if (e == 0) r = 0;
    else if (e <= 4) {
        r = nib_one(k, 0, m->top[e]);
        REQUIRE(r < 1u << e, CORRUPT);
    } else if (e <= 7) {
        r = nib_one(k, 0, m->top[e]);
        TRY(get_field(extra, e - 4, &bits));
        r = r << (e - 4) | bits;
    } else {
        uint32_t h = nib_one(k, 2 * *t, m->top[e]), g = nib_one(k, 2 * *t + 1, m->low[e]);
        *t = 1 - *t;
        TRY(get_field(extra, e - 8, &bits));
        r = h << (e - 4) | bits << 4 | g;
    }
    *d = (1u << e) + r;
    R[2] = R[1];
    R[1] = R[0];
    R[0] = *d;
    return OK;
}
static err small_varint(input *in, uint32_t *v)
{
    uint64_t x;
    size_t from = in->pos;
    TRY(get_varint(in, &x));
    REQUIRE(in->pos - from <= 4, CORRUPT);
    *v = (uint32_t)x;
    return OK;
}

static err lza_payload(input *in, uint32_t raw_len, size_t lo, bytes *out, lza_models *m, lza_step *seq, uint8_t *lit, uint8_t *first)
{
    static const uint8_t mc[16] = { 0, 1, 2, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 7 };
    uint8_t sub;
    uint32_t nseq, nlit, zl, zs;
    nibstream k;
    TRY(get_byte(in, &sub));
    REQUIRE(sub <= 1, CORRUPT);
    TRY(small_varint(in, &nseq));
    TRY(small_varint(in, &nlit));
    TRY(small_varint(in, &zl));
    TRY(small_varint(in, &zs));
    REQUIRE(nlit <= raw_len && nseq <= (raw_len - nlit) / 2, CORRUPT);
    REQUIRE((zl == 0) == (nlit == 0) && (zs == 0) == (nseq == 0), CORRUPT);
    size_t left = in->n - in->pos;
    REQUIRE(zl <= left && zs <= left - zl, CORRUPT);
    size_t nextra = left - zl - zs;
    bitinput extra = { in->p + in->pos, 8 * (uint64_t)nextra, 0 };
    const uint8_t *lits = in->p + in->pos + nextra, *seqs = lits + zl;
    in->pos = in->n;
    nib_reset(m, sizeof *m);

    uint32_t lit_left = nlit, out_left = raw_len;
    if (nseq) {
        TRY(nib_start(&k, seqs, zs, 5, 7));
        uint32_t w = list_rows(nseq);
        unsigned p[4] = { 0 }, q[4] = { 3, 3, 3, 3 };
        for (uint32_t i = 0; i < w; i++) {
            unsigned n = list_lanes(nseq, w, i), L[4], O[4], M[4];
            nibpair x[4];
            for (unsigned j = 0; j < n; j++) x[j] = (nibpair){ &m->len[q[j]][p[j]], &m->len2[p[j]] };
            nib_lanes(&k, n, x, L);
            for (unsigned j = 0; j < n; j++) x[j] = (nibpair){ &m->off[L[j] > 0][q[j]][L[j] > 0 ? L[j] > 2 : p[j] > 5], &m->off2[p[j]] };
            nib_lanes(&k, n, x, O);
            for (unsigned j = 0; j < n; j++) x[j] = (nibpair){ &m->ml[mc[O[j]]][L[j]], &m->ml2[L[j] > 0][p[j]] };
            nib_lanes(&k, n, x, M);
            for (unsigned j = 0; j < n; j++) {
                seq[(size_t)j * w + i] = (lza_step){ .L = (uint8_t)L[j], .O = (uint8_t)O[j], .M = (uint8_t)M[j] };
                p[j] = M[j];
                q[j] = O[j] < 3 ? O[j] : 3;
            }
        }
        uint32_t R[3] = { 1, 4, 8 };
        unsigned turn = 0;
        for (uint32_t i = 0; i < nseq; i++) {
            lza_step *s = &seq[i];
            s->ll = lza_length(&k, s->L, m->lx);
            s->ml = 2 + lza_length(&k, s->M, m->mx);
            TRY(lza_distance(&k, &extra, m, s->O, &turn, R, &s->d));
            REQUIRE(s->ll <= lit_left && s->ll <= out_left && s->ml <= out_left - s->ll, CORRUPT);
            lit_left -= s->ll;
            out_left -= s->ll + s->ml;
        }
        TRY(nib_end(&k));
    }
    REQUIRE(out_left == lit_left, CORRUPT);
    REQUIRE(bits_finished(&extra) == OK, CORRUPT);

    if (nlit) {
        /* first[i]: 0 inside a run, else 1 + f; at[i]: content offset mod 4, kept in the bits above */
        uint32_t i = 0;
        size_t at = out->n;
        unsigned f = 0;
        for (uint32_t s = 0; s <= nseq; s++) {
            uint32_t ll = s < nseq ? seq[s].ll : nlit - i;
            for (uint32_t j = 0; j < ll; j++, at++) first[i++] = (uint8_t)((j ? 0 : 1 + f) | (at % 4) << 3);
            if (s == nseq) break;
            at += seq[s].ml;
            f = (seq[s].M > 5) + 2u * (seq[s].O > 2);
        }
        TRY(nib_start(&k, lits, zl, 5, 7));
        uint32_t w = list_rows(nlit);
        for (uint32_t row = 0; row < w; row++) {
            unsigned n = list_lanes(nlit, w, row), H[4], low[4], P[4], Q[4], pos[4];
            nibpair x[4];
            for (unsigned j = 0; j < n; j++) {
                size_t item = (size_t)j * w + row;
                unsigned start = first[item] & 7, before = row ? lit[item - 1] : 0;
                pos[j] = first[item] >> 3;
                P[j] = start ? 255 + start : before;
                Q[j] = start ? 16 : before >> 4;
                x[j] = (nibpair){ &m->hi[P[j]], &m->hi2[pos[j]][Q[j]] };
            }
            nib_lanes(&k, n, x, H);
            for (unsigned j = 0; j < n; j++) x[j] = (nibpair){ &m->lo[P[j]][H[j]], &m->lo2[H[j]][Q[j]][pos[j]] };
            nib_lanes(&k, n, x, low);
            for (unsigned j = 0; j < n; j++) lit[(size_t)j * w + row] = (uint8_t)(H[j] << 4 | low[j]);
        }
        TRY(nib_end(&k));
    }

    uint32_t D = 1, next = 0;
    for (uint32_t s = 0; s <= nseq; s++) {
        uint32_t ll = s < nseq ? seq[s].ll : nlit - next;
        for (uint32_t j = 0; j < ll; j++) {
            uint8_t c = lit[next++];
            if (sub && out->n - lo >= D) c = (uint8_t)(c + out->p[out->n - D]);
            out->p[out->n++] = c;
        }
        if (s == nseq) break;
        D = seq[s].d;
        REQUIRE(D <= out->n - lo, CORRUPT);
        for (uint32_t j = 0; j < seq[s].ml; j++, out->n++) out->p[out->n] = out->p[out->n - D];
    }
    return OK;
}
static err decode_lza(input *payload, uint32_t raw_len, size_t lo, bytes *out)
{
    REQUIRE(raw_len <= 1u << 20, CORRUPT);
    lza_models *m = malloc(sizeof *m);
    lza_step *seq = malloc((raw_len / 2 + 1) * sizeof *seq);
    uint8_t *lit = malloc(raw_len + 1), *first = malloc(raw_len + 1);
    err e = m && seq && lit && first ? lza_payload(payload, raw_len, lo, out, m, seq, lit, first) : NOMEM;
    free(first);
    free(lit);
    free(seq);
    free(m);
    return e == TRUNCATED ? CORRUPT : e;
}

/* ---------- section 9: BWT ---------- */

static uint32_t le32(const uint8_t *p) { return (uint32_t)xxh_le(p, 4); }

/* 9.1 */
typedef struct {
    nibmodel hi[256], hi2[8][8], lo[256][16], lo2[16][8], len[256][8], len2[8][8][2], ext[4][5][2];
} run_models;
typedef struct { run_models lane[4]; uint8_t v[1 << 20], y[1 << 20]; } run_space;

static err bwt_segment(const uint8_t *in, uint32_t size, uint8_t *l, uint32_t n, run_space *t)
{
    static const uint8_t level[16] = { 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 5, 6, 7, 7, 7 };
    static const uint32_t base[4] = { 11, 27, 283, 4379 };
    static const unsigned nibbles[4] = { 1, 2, 3, 5 };
    if (size == n) { memcpy(l, in, n); return OK; }
    REQUIRE(size < n && size >= 20, CORRUPT);
    uint32_t r = le32(in);
    REQUIRE(r >= 1 && r <= n, CORRUPT);
    nibstream k;
    TRY(nib_start(&k, in + 4, size - 4, 4, 5));
    nib_reset(t->lane, sizeof t->lane);
    struct { unsigned v1, v2, k1, k2; uint8_t S[256]; } c[4];
    memset(c, 0, sizeof c);
    uint32_t w = list_rows(r);
    for (uint32_t row = 0; row < w; row++) {
        unsigned lanes = list_lanes(r, w, row), H[4], low[4], Y[4];
        nibpair x[4];
        for (unsigned j = 0; j < lanes; j++) x[j] = (nibpair){ &t->lane[j].hi2[c[j].k1][c[j].k2], &t->lane[j].hi[c[j].v1] };
        nib_lanes(&k, lanes, x, H);
        for (unsigned j = 0; j < lanes; j++) x[j] = (nibpair){ &t->lane[j].lo2[H[j]][c[j].k1], &t->lane[j].lo[c[j].v1][H[j]] };
        nib_lanes(&k, lanes, x, low);
        for (unsigned j = 0; j < lanes; j++) {
            unsigned v = H[j] << 4 | low[j], S = c[j].S[v];
            x[j] = (nibpair){ &t->lane[j].len2[c[j].k1][S][c[j].v2 == v], &t->lane[j].len[v][S] };
        }
        nib_lanes(&k, lanes, x, Y);
        for (unsigned j = 0; j < lanes; j++) {
            unsigned v = H[j] << 4 | low[j];
            t->v[(size_t)j * w + row] = (uint8_t)v;
            t->y[(size_t)j * w + row] = (uint8_t)Y[j];
            c[j].k2 = c[j].k1;
            c[j].v2 = c[j].v1;
            c[j].v1 = v;
            c[j].k1 = c[j].S[v] = level[Y[j]];
        }
    }
    uint32_t at = 0;
    for (uint32_t i = 0; i < r; i++) {
        uint32_t len = 1u + t->y[i];
        if (t->y[i] > 10) {
            unsigned q = t->y[i] - 11u;
            REQUIRE(q < 4, CORRUPT);
            uint32_t rest = 0;
            for (unsigned b = nibbles[q]; b > 0; b--) rest = 16 * rest + nib_one(&k, (b - 1) % 4, t->lane[0].ext[q][b - 1]);
            len = 1 + base[q] + rest;
        }
        REQUIRE(len <= n - at, CORRUPT);
        memset(l + at, t->v[i], len);
        at += len;
    }
    REQUIRE(at == n, CORRUPT);
    return nib_end(&k);
}

/* 9.2 */
typedef struct {
    uint32_t e[2049];
    int32_t SQ[4096], ST[4096];
    int32_t w[2][8192][6], map[2][512][33];
    uint16_t a0[256], a1[256], a2[256][256], a3[256][256], a4[65536][16], a5[8][8][256];
    uint16_t b0[256][64], b1[8][8][64], b2[256][8][64], b3[256][256][16], b4[8][8][8][64], b5[256][256][16];
    uint32_t x1, x2, x;
    const uint8_t *in;
    size_t n, pos;
    int bad;
} dense;

static uint32_t dense_byte(dense *m)
{
    if (m->pos < m->n) return m->in[m->pos++];
    m->bad = 1;
    return 0;
}
static unsigned dense_decode(dense *m, uint32_t p)
{
    uint32_t mid = m->x1 + (uint32_t)(((uint64_t)(m->x2 - m->x1) * p) >> 16);
    unsigned y = m->x <= mid;
    if (y) m->x2 = mid; else m->x1 = mid + 1;
    for (int k = 0; k < 3 && m->x1 >> 24 == m->x2 >> 24; k++) {
        m->x1 <<= 8;
        m->x2 = m->x2 << 8 | 255;
        m->x = m->x << 8 | dense_byte(m);
    }
    return y;
}
static int32_t limit(int32_t v, int32_t least, int32_t most) { return v < least ? least : v > most ? most : v; }
static void dense_start(dense *m, const uint8_t *in, size_t n)
{
    uint64_t e = 1u << 30;
    for (int i = 0; i <= 2048; i++) { m->e[i] = (uint32_t)e; e = (e * 1069555701u + (1u << 29)) >> 30; }
    for (int i = 0; i < 4096; i++) {
        int z = i - 2048;
        uint64_t one = 1u << 30, v = z < 0 ? ((uint64_t)m->e[-z] << 16) / (one + m->e[-z]) : ((uint64_t)1 << 46) / (one + m->e[z]);
        m->SQ[i] = limit((int32_t)v, 32, 65503);
    }
    for (int i = 0; i < 4096; i++) {
        int j = 0;
        while (j < 4095 && m->SQ[j] < 16 * i + 8) j++;
        m->ST[i] = j - 2048;
    }
    for (int t = 0; t < 2; t++) {
        for (int i = 0; i < 8192; i++) for (int j = 0; j < 6; j++) m->w[t][i][j] = 4915;
        for (int i = 0; i < 512; i++) for (int j = 0; j <= 32; j++) m->map[t][i][j] = m->SQ[j == 32 ? 4095 : 128 * j];
    }
    uint16_t *const table[] = { m->a0, m->a1, m->a2[0], m->a3[0], m->a4[0], m->a5[0][0], m->b0[0], m->b1[0][0], m->b2[0][0], m->b3[0][0], m->b4[0][0][0], m->b5[0][0] };
    const size_t size[] = { sizeof m->a0, sizeof m->a1, sizeof m->a2, sizeof m->a3, sizeof m->a4, sizeof m->a5, sizeof m->b0, sizeof m->b1, sizeof m->b2, sizeof m->b3, sizeof m->b4, sizeof m->b5 };
    for (int i = 0; i < 12; i++) for (size_t j = 0; j < size[i] / 2; j++) table[i][j] = 32768;
    m->in = in;
    m->n = n;
    m->pos = 0;
    m->bad = 0;
    m->x1 = 0;
    m->x2 = 0xFFFFFFFFu;
    for (int i = 0; i < 4; i++) m->x = m->x << 8 | dense_byte(m);
}
static unsigned dense_decision(dense *m, int t, uint16_t *const q[6], unsigned W, unsigned A)
{
    static const int r[2][6] = { { 4, 7, 5, 5, 4, 5 }, { 6, 5, 5, 5, 5, 6 } };
    int32_t s[6], sum = 0, *w = m->w[t][W], *map = m->map[t][A];
    for (int i = 0; i < 6; i++) {
        s[i] = m->ST[*q[i] >> 4];
        sum += s[i] * w[i];
    }
    int32_t z = limit(sum >> 14, -2047, 2047) + 2048, p = m->SQ[z], j = z >> 7, f = z & 127;
    int32_t o = limit((p + ((map[j] * (128 - f) + map[j + 1] * f) >> 7)) >> 1, 16, 65520);
    unsigned y = dense_decode(m, (uint32_t)o);
    int32_t T = y ? 65535 : 0, *cell = &map[j + (f > 63)];
    *cell += (T - *cell) >> 6;
    for (int i = 0; i < 6; i++) {
        w[i] = limit(w[i] + ((2 * s[i] * ((T - p) >> 1) + 32768) >> 16), -32768, 32767);
        *q[i] = (uint16_t)(*q[i] + ((T - *q[i]) >> r[t][i]));
    }
    return y;
}
typedef struct { unsigned v1, v2, v3, k1, k2; uint8_t S[256], S2[256]; } dense_past;
static unsigned dense_length(dense *m, const dense_past *h, unsigned v, unsigned i)
{
    unsigned j = i < 15 ? i : 15, S = h->S[v];
    uint16_t *q[6] = { &m->b0[v][i], &m->b1[h->k1][4 * (h->v2 == v) + (h->v3 == v)][i], &m->b2[v][S][i],
                       &m->b3[v][h->v1][j], &m->b4[S][h->S2[v]][h->k1][i], &m->b5[h->v2][v][j] };
    return dense_decision(m, 1, q, 1024 + 64 * S + i, 64 * S + i);
}
static uint32_t dense_row(const dense_past *h, uint32_t u) { return ((h->v1 << 13 | h->v2 << 5 | u) * 0x9E3779B1u) >> 16; }
static err bwt_dense(const uint8_t *in, size_t size, uint8_t *l, uint32_t N, dense *m)
{
    static const uint32_t up_to[7] = { 1, 2, 4, 8, 16, 64, 1024 };
    dense_past h;
    memset(&h, 0, sizeof h);
    dense_start(m, in, size);
    for (uint32_t at = 0; at < N;) {
        unsigned n = 1;
        for (unsigned b = 0; b < 8; b++) {
            uint32_t row = b < 4 ? dense_row(&h, 1) : dense_row(&h, n >> (b - 4)), g = b < 4 ? n : (1u << (b - 4)) + n % (1u << (b - 4));
            uint16_t *q[6] = { &m->a0[n], &m->a1[n], &m->a2[h.v1][n], &m->a3[h.v2][n], &m->a4[row][g], &m->a5[h.k1][h.k2][n] };
            n = 2 * n + dense_decision(m, 0, q, 8 * h.k1 + 64 * (h.v1 == h.v3) + b, n);
        }
        unsigned v = n - 256, u = 0;
        while (dense_length(m, &h, v, u)) REQUIRE(++u < 24, CORRUPT);
        uint32_t R = 1;
        unsigned start = 24 + 4 * (u < 7 ? u : 7);
        for (unsigned i = 0; i < u; i++)
            R = 2 * R + (i == 0 ? dense_length(m, &h, v, start) : i == 1 ? dense_length(m, &h, v, start + 1 + R % 2) : dense_decode(m, 32768));
        REQUIRE(R <= N - at && !m->bad, CORRUPT);
        memset(l + at, (int)v, R);
        at += R;
        h.S2[v] = h.S[v];
        h.k2 = h.k1;
        h.k1 = 0;
        while (h.k1 < 7 && R > up_to[h.k1]) h.k1++;
        h.S[v] = (uint8_t)h.k1;
        h.v3 = h.v2;
        h.v2 = h.v1;
        h.v1 = v;
    }
    REQUIRE(!m->bad && m->pos == m->n, CORRUPT);
    return OK;
}

/* Rebuilds y from the end, and checks the rows, which a decoder may leave out. */
static err bwt_invert(const uint8_t *l, uint32_t N, uint32_t prim, const uint8_t *rows, unsigned g, uint32_t *F, uint8_t *y)
{
    uint32_t C[256], sum = 1;
    memset(C, 0, sizeof C);
    for (uint32_t i = 0; i < N; i++) C[l[i]]++;
    for (int c = 0; c < 256; c++) { uint32_t k = C[c]; C[c] = sum; sum += k; }
    for (uint32_t p = 0; p <= N; p++) if (p != prim) F[p] = C[l[p - (p > prim)]]++;
    uint32_t p = 0;
    for (uint32_t i = N; i > 0; i--) {
        REQUIRE(p != prim, CORRUPT);
        y[i - 1] = l[p - (p > prim)];
        p = F[p];
        uint32_t k = (i - 1) >> g;
        if (k && (i - 1) == k << g) REQUIRE(p == le32(rows + 4 * (k - 1)), CORRUPT);
    }
    REQUIRE(p == prim, CORRUPT);
    return OK;
}
static err bwt_payload(input *in, uint32_t raw_len, bytes *out, uint8_t *l, uint32_t *F, run_space *t, dense *m)
{
    uint32_t N = raw_len & ~1u, stored, segments = (N + (1u << 20) - 1) >> 20;
    unsigned g = 12;
    input head, sizes;
    while ((N - 1) >> g >= 512) g++;
    stored = (N - 1) >> g;
    REQUIRE(in->n >= 6 + 4 * (size_t)stored, CORRUPT);
    TRY(get_span(in, 6 + 4 * (uint64_t)stored, &head));
    uint32_t prim = le32(head.p);
    REQUIRE(prim >= 1 && prim <= N, CORRUPT);
    REQUIRE((raw_len & 1) || head.p[4] == 0, CORRUPT);
    REQUIRE(head.p[5] <= 1, CORRUPT);
    for (uint32_t i = 0; i < stored; i++) REQUIRE(le32(head.p + 6 + 4 * i) >= 1 && le32(head.p + 6 + 4 * i) <= N, CORRUPT);
    if (head.p[5] == 0) {
        REQUIRE(in->n - in->pos >= 4 * (size_t)segments, CORRUPT);
        TRY(get_span(in, 4 * (uint64_t)segments, &sizes));
        for (uint32_t i = 0; i < segments; i++) {
            input part;
            uint32_t from = i << 20, n = N - from < 1u << 20 ? N - from : 1u << 20;
            REQUIRE(le32(sizes.p + 4 * i) <= in->n - in->pos, CORRUPT);
            TRY(get_span(in, le32(sizes.p + 4 * i), &part));
            TRY(bwt_segment(part.p, (uint32_t)part.n, l + from, n, t));
        }
        REQUIRE(in->pos == in->n, CORRUPT);
    } else TRY(bwt_dense(in->p + in->pos, in->n - in->pos, l, N, m));
    TRY(bwt_invert(l, N, prim, head.p + 6, g, F, out->p + out->n));
    out->n += N;
    if (raw_len & 1) out->p[out->n++] = head.p[4];
    return OK;
}
static err decode_bwt(input *payload, uint32_t raw_len, bytes *out)
{
    REQUIRE(raw_len >= 4096, CORRUPT);
    uint8_t *l = malloc(raw_len);
    uint32_t *F = malloc(((size_t)raw_len + 1) * sizeof *F);
    run_space *t = malloc(sizeof *t);
    dense *m = calloc(1, sizeof *m);
    err e = l && F && t && m ? bwt_payload(payload, raw_len, out, l, F, t, m) : NOMEM;
    free(m);
    free(t);
    free(F);
    free(l);
    return e == TRUNCATED ? CORRUPT : e;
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

/* ---------- section 10: word codes ---------- */

typedef struct {
    int digit[256];              /* of a code value, else -1 */
    int escape, capital;
    size_t one, values, words;
    uint32_t begin[65536 + 1];   /* word i is letters[begin[i]..begin[i + 1]) */
    uint8_t letters[1 << 20];
} dictionary;

static err read_dictionary(const uint8_t *p, size_t n, dictionary *d)
{
    REQUIRE(n >= 2, CORRUPT);
    size_t k = p[0], at = 2 + k, used = 0;
    REQUIRE(k >= 3 && n >= at, CORRUPT);
    d->one = p[1];
    d->values = k - 2;
    REQUIRE(d->one <= d->values, CORRUPT);
    for (int c = 0; c < 256; c++) d->digit[c] = -1;
    for (size_t i = 0; i < k; i++) {
        REQUIRE(i == 0 || p[2 + i] > p[1 + i], CORRUPT);
        if (i >= 2) d->digit[p[2 + i]] = (int)i - 2;
    }
    d->escape = p[2];
    d->capital = p[3];
    d->words = 0;
    while (at < n) {
        d->begin[d->words] = (uint32_t)used;
        while (at < n && p[at] != 0x0A) d->letters[used++] = p[at++];
        REQUIRE(at < n, CORRUPT);
        at++;
        size_t length = used - d->begin[d->words];
        REQUIRE(length >= 1 && length <= 40, CORRUPT);
        d->words++;
        REQUIRE(d->words <= d->one + (d->values - d->one) * d->values, CORRUPT);
    }
    d->begin[d->words] = (uint32_t)used;
    return OK;
}

/* One block of coded text, item by item. */
static err expand_words(const dictionary *d, const uint8_t *y, size_t n, bytes *out)
{
    enum { START, WORD, LETTER, OTHER } before = START, now;
    size_t first = out->n, i = 0;
    while (i < n) {
        const uint8_t *from = &y[i];
        size_t length = 1;
        int invert = 0;
        if (y[i] == d->capital) {
            invert = 0x20;
            i++;
            REQUIRE(i < n && d->digit[y[i]] >= 0, CORRUPT);
        }
        if (d->digit[y[i]] >= 0) {
            size_t e = (size_t)d->digit[y[i++]];
            if (e >= d->one) {
                REQUIRE(i < n && d->digit[y[i]] >= 0, CORRUPT);
                e = d->one + (e - d->one) * d->values + (size_t)d->digit[y[i++]];
            }
            REQUIRE(e < d->words, CORRUPT);
            from = &d->letters[d->begin[e]];
            length = d->begin[e + 1] - d->begin[e];
            now = WORD;
        } else {
            if (y[i] == d->escape) {
                i++;
                REQUIRE(i < n, CORRUPT);
            }
            from = &y[i++];
            now = (*from >= 'A' && *from <= 'Z') || (*from >= 'a' && *from <= 'z') || *from > 0x7F ? LETTER : OTHER;
        }
        TRY(reserve(out, length + 1));
        if ((before == WORD && now != OTHER) || (before == LETTER && now == WORD)) out->p[out->n++] = 0x20;
        for (size_t j = 0; j < length; j++) out->p[out->n++] = (uint8_t)(from[j] ^ (j == 0 ? invert : 0));
        REQUIRE(out->n - first <= (1u << 22), CORRUPT);
        before = now;
    }
    return OK;
}

/* Appends one block to the coded text; a WORDS block also becomes the dictionary. */
static err coded_block(input *in, unsigned type, uint64_t raw_len, bytes *text, dictionary *d)
{
    input payload;
    uint64_t comp_len;
    uint8_t value;
    TRY(reserve(text, raw_len));
    if (type == 0) {
        TRY(get_span(in, raw_len, &payload));
        if (raw_len) memcpy(text->p + text->n, payload.p, (size_t)raw_len);
        text->n += (size_t)raw_len;
    } else if (type == 1) {
        TRY(get_byte(in, &value));
        memset(text->p + text->n, value, (size_t)raw_len);
        text->n += (size_t)raw_len;
    } else {
        TRY(get_varint(in, &comp_len));
        REQUIRE(comp_len >= 1 && comp_len < raw_len, CORRUPT);
        TRY(get_span(in, comp_len, &payload));
        TRY(decode_lza(&payload, (uint32_t)raw_len, 0, text));
        if (type == 6) TRY(read_dictionary(text->p, text->n, d));
    }
    return OK;
}

static err decode_blocks(input *in, uint64_t max_output, bytes *out, cm **model, bytes *text, dictionary *dict)
{
    header h;
    TRY(get_header(in, max_output, &h));
    const size_t window = (size_t)1 << h.wlog;
    const uint64_t block_max = window < (1u << 24) ? window : 1u << 24;
    size_t reset_at = 0;
    uint64_t cm_earliest = 0;
    int coded = 0;                           /* since the last RESET: section 10 */

    for (int first = 1, last = 0; !last; first = 0) {
        uint8_t tag, value;
        uint64_t raw_len, comp_len;
        input payload;

        TRY(get_byte(in, &tag));
        unsigned type = tag & 7;
        int reset = (tag >> 3) & 1;
        last = tag >> 7;
        REQUIRE(type <= 6, UNSUPPORTED);
        REQUIRE(reset || !first, CORRUPT);
        REQUIRE((tag & 0x70) == 0, CORRUPT);

        TRY(get_varint(in, &raw_len));
        REQUIRE(raw_len <= block_max, CORRUPT);
        REQUIRE(raw_len > 0 || (type == 0 && last), CORRUPT);
        if (type == 6) REQUIRE(reset && !last && raw_len <= ((uint64_t)1 << 20), CORRUPT);
        if (reset) {
            coded = type == 6;
            text->n = 0;
        }
        if (coded) {
            uint64_t most = h.has_size && h.size < window ? h.size : window;
            REQUIRE(raw_len <= most - text->n, CORRUPT);
            REQUIRE(type == 6 || type == 4 || (type <= 1 && raw_len <= ((uint64_t)1 << 20)), CORRUPT);
            if (reset) {
                cm_free(*model);
                *model = NULL;
            }
            TRY(coded_block(in, type, raw_len, text, dict));
            if (type != 6) {
                TRY(expand_words(dict, text->p + (text->n - raw_len), (size_t)raw_len, out));
                if (h.has_size) REQUIRE(out->n <= h.size && (!last || out->n == h.size), CORRUPT);
                REQUIRE(out->n <= max_output, OUTPUT_LIMIT);
            }
            continue;
        }
        if (h.has_size) {
            REQUIRE(raw_len <= h.size - out->n, CORRUPT);
            REQUIRE(!last || raw_len == h.size - out->n, CORRUPT);
        }
        REQUIRE(raw_len <= max_output - out->n, OUTPUT_LIMIT);

        /* The limits of the block's history: section 2. */
        if (reset) {
            reset_at = out->n;
            cm_free(*model);
            *model = NULL;
        }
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
        default:                             /* 2 to 5 */
            TRY(get_varint(in, &comp_len));
            REQUIRE(comp_len >= 1 && comp_len < raw_len, CORRUPT);
            TRY(get_span(in, comp_len, &payload));
            TRY(reserve(out, raw_len));
            if (type == 2) TRY(decode_lz(&payload, (uint32_t)raw_len, lo, out));
            else if (type == 4) TRY(decode_lza(&payload, (uint32_t)raw_len, lo, out));
            else if (type == 5) TRY(decode_bwt(&payload, (uint32_t)raw_len, out));
            else TRY(decode_cm(&payload, (uint32_t)raw_len, lo, out, model, &cm_earliest));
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

/* Decodes one frame and appends its content to out. in->pos ends just after the frame. */
static err decode_frame(input *in, uint64_t max_output, bytes *out)
{
    cm *model = NULL;
    bytes text = { 0 };
    dictionary *dict = malloc(sizeof *dict);
    err e = dict ? decode_blocks(in, max_output, out, &model, &text, dict) : NOMEM;
    free(dict);
    free(text.p);
    cm_free(model);
    return e;
}

/* Must succeed before anything is decoded. */
static int self_check(void) { return ref_xxh64_ok() && cm_tables(); }

/* ---------- command line ---------- */

static err read_file(FILE *f, bytes *b)
{
    size_t got;
    do {
        TRY(reserve(b, 65536));
        got = fread(b->p + b->n, 1, 65536, f);
        b->n += got;
    } while (got > 0);
    return ferror(f) ? IOERR : OK;
}

#ifndef AER_REF_NO_MAIN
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
    err e = read_file(f, file);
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
    if (!self_check()) {
        fputs("self-check failed\n", stderr);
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
