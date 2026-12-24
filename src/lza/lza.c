/* Format: FORMAT.md, block type 4. One walk over the symbols serves encoder and decoder, so both use the same contexts. */
#include "lza.h"

typedef struct {
    nib lit_hi[260], lit_lo[260][16], lit_hi2[4][17], lit_lo2[16][17][4];
    nib len[4][16], len2[16], len_x[4][6][2];
    nib off[2][4][16], off2[16], off_far, off_top[31][2], off_low[31], off_small[8][2];
    nib ml[8][16], ml2[2][16], ml_x[4][6][2];
} models;
size_t lza_model_size(void) { return sizeof(models); }

typedef struct { uint8_t *w; const uint8_t *p, *end; uint64_t acc; unsigned have; int bad; } bitio;
static inline uint32_t raw_bits(bitio *b, int enc, uint32_t v, unsigned n) {
    if (enc) {
        b->acc |= (uint64_t)v << b->have;
        for (b->have += n; b->have >= 8; b->have -= 8, b->acc >>= 8) {
            if (b->w && b->w < b->end) *b->w++ = (uint8_t)b->acc;
            else b->bad = 1;
        }
        return v;
    }
    while (b->have < n) {
        if (b->p == b->end) { b->bad = 1; return 0; }
        b->acc |= (uint64_t)*b->p++ << b->have;
        b->have += 8;
    }
    v = (uint32_t)(b->acc & ((UINT64_C(1) << n) - 1));
    b->acc >>= n;
    b->have -= n;
    return v;
}

/* Lengths: 0..11 directly, else a class whose rest is sent in nibbles, highest first. */
static const uint32_t len_base[5] = {12, 28, 284, 65820, UINT32_MAX};
static const uint8_t len_nibs[4] = {1, 2, 4, 6};
static inline unsigned len_class(uint32_t v) { return v < 12 ? v : v < 28 ? 12 : v < 284 ? 13 : v < 65820 ? 14 : 15; }
static inline uint32_t len_rest(nib_coder *k, int enc, nib x[4][6][2], unsigned c, uint32_t v) {
    if (c < 12) return c;
    c -= 12;
    uint32_t w = v - len_base[c], r = 0;
    for (int i = len_nibs[c] - 1; i >= 0; i--) r = r << 4 | nib_code(k, enc, &x[c][i][0], 5, &x[c][i][1], 7, w >> 4 * i & 15);
    return r + len_base[c];
}

/* All sequences. Decoding stops with an error as soon as the output would pass raw. */
static inline int walk_seqs(const int enc, models *m, nib_coder *k, bitio *b, lza_seq *q, uint32_t nseq, uint32_t nlit, uint32_t raw) {
    uint32_t rep[3] = {1, 4, 8}, lits = 0, out = 0;
    unsigned pm = 0, po = 3;
    for (uint32_t i = 0; i < nseq; i++, q++) {
        unsigned lc = nib_code(k, enc, &m->len[po][pm], 5, &m->len2[pm], 7, enc ? len_class(q->ll) : 0);
        uint32_t ll = len_rest(k, enc, m->len_x, lc, enc ? q->ll : 0);
        unsigned o = 0, lb = 0, kind = 3;
        uint32_t d = enc ? q->d : 0;
        if (enc) {
            for (o = 0; o < 3 && d != rep[o]; o++) {}
            if (o == 3) { lb = 31u - (unsigned)__builtin_clz(d); o = lb < 8 ? 3 : lb < 19 ? lb - 4 : 15; }
        }
        o = nib_code(k, enc, &m->off[ll > 0][po][ll > 0 ? lc > 2 : pm > 5], 5, &m->off2[pm], 7, o);
        if (o < 3) {
            kind = o;
            d = rep[o];
        } else {
            uint32_t r = d;
            if (o == 3 || o == 15) {
                lb = nib_code(k, enc, &m->off_small[o == 15][0], 5, &m->off_small[o == 15][1], 7, o == 3 ? lb : lb - 19);
                if (o == 3 && lb > 7) return 0;
                if (o == 15 && (lb += 19) > 30) return 0;
            } else lb = o + 4;
            r = enc ? d - (1u << lb) : 0;
            if (lb <= 4) r = lb ? nib_code(k, enc, &m->off_top[lb][0], 5, &m->off_top[lb][1], 7, r) : 0;
            else {
                unsigned top = nib_code(k, enc, &m->off_top[lb][0], 5, &m->off_top[lb][1], 7, r >> (lb - 4)), rest = lb - 4;
                uint32_t low = 0, mid = r & ((1u << rest) - 1);
                if (lb >= 8) {
                    mid = raw_bits(b, enc, mid >> 4, rest - 4);
                    low = nib_code(k, enc, &m->off_low[lb], 5, &m->off_low[lb], 7, r & 15);
                    r = top << rest | mid << 4 | low;
                } else r = top << rest | raw_bits(b, enc, mid, rest);
            }
            if (r >> lb) return 0;
            d = (1u << lb) + r;
        }
        if (kind > 1) rep[2] = rep[1];
        if (kind > 0) rep[1] = rep[0];
        rep[0] = d;
        unsigned mc = nib_code(k, enc, &m->ml[kind == 3 ? 3 + (lb > 8) + (lb > 12) + (lb > 16) + (lb > 20) : kind][lc], 5, &m->ml2[ll > 0][pm], 7,
                               enc ? len_class(q->ml - LZA_MIN) : 0);
        uint32_t ml = len_rest(k, enc, m->ml_x, mc, enc ? q->ml - LZA_MIN : 0) + LZA_MIN;
        if (!enc) {
            if (ll > nlit - lits || ml > raw - out || ll > raw - out - ml) return 0;
            *q = (lza_seq){ll, ml, d};
        }
        lits += ll;
        out += ll + ml;
        pm = mc;
        po = kind;
    }
    return raw - out == nlit - lits;
}

/* All literals, in runs. The context of the first one of a run is the match before it, because its left neighbour is unknown here. */
static inline void walk_lits(const int enc, models *m, nib_coder *k, const lza_tokens *t, uint32_t pos) {
    uint8_t *x = t->lit, *end = x + t->nlit;
    unsigned first = 257;
    uint32_t r1 = 1, r2 = 4, r3 = 8;
    for (uint32_t i = 0; i <= t->nseq; i++) {
        uint8_t *stop = i < t->nseq ? x + t->seq[i].ll : end;
        for (unsigned prev = 256 + first % 4; x < stop; x++, pos++) {
            unsigned c = enc ? *x : 0, w = prev > 255 ? 16 : prev >> 4;
            unsigned h = nib_code(k, enc, &m->lit_hi[prev], 5, &m->lit_hi2[pos & 3][w], 7, c >> 4);
            unsigned l = nib_code(k, enc, &m->lit_lo[prev][h], 5, &m->lit_lo2[h][w][pos & 3], 7, c & 15);
            prev = h << 4 | l;
            if (!enc) *x = (uint8_t)prev;
        }
        if (i < t->nseq) {
            uint32_t d = t->seq[i].d, ml = t->seq[i].ml;
            int far = d != r1 && d != r2 && d != r3;
            if (d != r1) { if (d != r2) r3 = r2; r2 = r1; r1 = d; }
            first = (unsigned)(ml > 7) + 2u * (unsigned)far;
            pos += ml;
        }
    }
}

static uint8_t *put(uint8_t *p, uint32_t v) {
    for (; v > 127; v >>= 7) *p++ = (uint8_t)(v | 128);
    *p++ = (uint8_t)v;
    return p;
}
static int get(const uint8_t **p, const uint8_t *end, uint32_t *v) {
    *v = 0;
    for (unsigned s = 0; s < 28; s += 7) {
        if (*p == end) return 0;
        uint8_t c = *(*p)++;
        *v |= (uint32_t)(c & 127) << s;
        if (c < 128) return c || !s;
    }
    return 0;
}

size_t lza_write(const lza_tokens *t, uint32_t start, uint32_t raw, void *vm, nib_rec *rec, uint8_t *out, size_t cap) {
    models *m = vm;
    uint8_t *end = out + cap;
    if (cap < 24) return 0;
    nib_init(m, sizeof *m);
    /* The raw bits grow from the front, the two streams from the back; then everything moves to its place. */
    bitio b = {.w = out, .end = end};
    nib_coder k = {.rec = rec};
    walk_seqs(1, m, &k, &b, t->seq, t->nseq, t->nlit, raw);
    if (b.have) raw_bits(&b, 1, 0, 8 - b.have);
    if (b.bad) return 0;
    uint8_t *seq = end;
    if (t->nseq && !(seq = nib_flush(&k, b.w, end))) return 0;
    k.n = 0;
    walk_lits(1, m, &k, t, start);
    uint8_t *lit = seq;
    if (t->nlit && !(lit = nib_flush(&k, b.w, seq))) return 0;
    uint8_t head[17], *h = head;
    *h++ = (uint8_t)t->sub;
    h = put(h, t->nseq);
    h = put(h, t->nlit);
    h = put(h, (uint32_t)(seq - lit));
    h = put(h, (uint32_t)(end - seq));
    size_t nh = (size_t)(h - head), nb = (size_t)(b.w - out), ns = (size_t)(end - lit);
    if (nh + nb + ns > cap || (size_t)(lit - b.w) < nh) return 0;
    memmove(out + nh, out, nb);
    memcpy(out, head, nh);
    memmove(out + nh + nb, lit, ns);
    return nh + nb + ns;
}

aer_status lza_read(lza_tokens *t, uint32_t start, uint32_t raw, void *vm, const uint8_t *in, size_t n) {
    models *m = vm;
    const uint8_t *p = in, *end = in + n;
    uint32_t zl, zs;
    if (!n || *p > 1) return AER_E_CORRUPT;
    t->sub = *p++;
    if (!get(&p, end, &t->nseq) || !get(&p, end, &t->nlit) || !get(&p, end, &zl) || !get(&p, end, &zs)) return AER_E_CORRUPT;
    if (t->nlit > raw || t->nseq > (raw - t->nlit) / LZA_MIN || (size_t)(end - p) < (size_t)zl + zs || !zl != !t->nlit || !zs != !t->nseq) return AER_E_CORRUPT;
    nib_init(m, sizeof *m);
    const uint8_t *lit = end - zs - zl;
    bitio b = {.p = p, .end = lit};
    nib_coder k = {0};
    if (t->nseq) nib_open(&k, end - zs, zs);
    if (!walk_seqs(0, m, &k, &b, t->seq, t->nseq, t->nlit, raw) || (t->nseq && !nib_done(&k))) return AER_E_CORRUPT;
    if (b.bad || b.p != b.end || b.have > 7 || b.acc) return AER_E_CORRUPT;
    if (t->nlit) {
        nib_open(&k, lit, zl);
        walk_lits(0, m, &k, t, start);
        if (!nib_done(&k)) return AER_E_CORRUPT;
    }
    return AER_OK;
}

aer_status lza_copy(const lza_tokens *t, uint8_t *base, uint32_t lo, uint32_t start, uint32_t raw) {
    uint8_t *o = base + start, *end = o + raw;
    const uint8_t *x = t->lit, *xend = x + t->nlit;
    uint32_t last = 1;
    for (uint32_t i = 0; i <= t->nseq; i++) {
        lza_seq q = i < t->nseq ? t->seq[i] : (lza_seq){(uint32_t)(xend - x), 0, 1};
        if (t->sub) {           /* bytes before lo count as 0 */
            for (uint32_t k = 0; k < q.ll; k++) o[k] = (uint8_t)(x[k] + ((size_t)(o + k - base) >= (size_t)lo + last ? o[(ptrdiff_t)k - (ptrdiff_t)last] : 0));
        } else if (end - o >= (ptrdiff_t)q.ll + 16 && xend - x >= (ptrdiff_t)q.ll + 16) {
            for (uint32_t k = 0; k < q.ll; k += 16) memcpy(o + k, x + k, 16);
        } else memcpy(o, x, q.ll);
        o += q.ll;
        x += q.ll;
        if (!q.ml) break;
        uint32_t d = last = q.d, ml = q.ml;
        if (d > (size_t)(o - base) - lo) return AER_E_CORRUPT;
        const uint8_t *f = o - d;
        uint8_t *w = o;
        o += ml;
        if (d >= 16 && end - o >= 16) {
            for (uint32_t k = 0; k < ml; k += 16) memcpy(w + k, f + k, 16);
        } else {
            for (; ml > d; d *= 2) { memcpy(w, f, d); w += d; ml -= d; }
            memcpy(w, f, ml);
        }
    }
    return AER_OK;
}
