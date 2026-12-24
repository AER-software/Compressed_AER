/* Format: FORMAT.md, block type 4. One walk over the symbols serves encoder and decoder, so both use the same contexts. */
#include "lza.h"

typedef struct {
    nib lit_hi[260], lit_lo[260][16], lit_hi2[4][17], lit_lo2[16][17][4];
    nib len[4][16], len2[16], len_x[4][6][2];
    nib off[2][4][16], off2[16], off_top[31][2], off_low[31][2], off_small[2][2];
    nib ml[8][16], ml2[2][16], ml_x[4][6][2];
} models;
/* Match-length context of an offset class. */
static const uint8_t ml_ctx[16] = {0, 1, 2, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 7};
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
static const uint32_t len_base[4] = {12, 28, 284, 65820};
static const uint8_t len_nibs[4] = {1, 2, 4, 6};
static inline unsigned len_class(uint32_t v) { return v < 12 ? v : v < 28 ? 12 : v < 284 ? 13 : v < 65820 ? 14 : 15; }
static uint32_t len_rest(nib_coder *k, const int mode, nib x[4][6][2], unsigned c, uint32_t v) {
    c -= 12;
    uint32_t w = v - len_base[c], r = 0;
    for (unsigned i = len_nibs[c]; i-- > 0;) r = r << 4 | nib_code(k, mode, i & 3, &x[c][i][0], &x[c][i][1], w >> 4 * i & 15);
    return r + len_base[c];
}
/* Offset class: 0..2 a recent distance, 3 and 15 ends of the range of log2(distance), 4..14 log2 = 8..18. */
static inline unsigned off_class(unsigned lb) { return lb < 8 ? 3 : lb < 19 ? lb - 4 : 15; }

/* A list of n items is cut in NIB_LANES equal parts, the last one shorter. All lanes take one step in turn. */
static inline uint32_t lane_size(uint32_t n) { return (n + NIB_LANES - 1) / NIB_LANES; }

typedef struct { unsigned pm, pk; } seq_ctx;
static inline __attribute__((always_inline)) void seq_step(const int mode, const unsigned j, models *m, nib_coder *k, seq_ctx *c, uint8_t *q) {
    unsigned lc = nib_code(k, mode, j, &m->len[c->pk][c->pm], &m->len2[c->pm], q[0]), any = lc > 0;
    unsigned o = nib_code(k, mode, j, &m->off[any][c->pk][any ? lc > 2 : c->pm > 5], &m->off2[c->pm], q[1]);
    unsigned mc = nib_code(k, mode, j, &m->ml[ml_ctx[o]][lc], &m->ml2[any][c->pm], q[2]);
    if (mode != NIB_ENC) q[0] = (uint8_t)lc, q[1] = (uint8_t)o, q[2] = (uint8_t)mc;
    c->pm = mc;
    c->pk = o < 3 ? o : 3;
}
/* cls: length class, offset class and match class of every sequence. */
static inline __attribute__((always_inline)) void walk_classes(const int mode, models *m, nib_coder *shared, uint8_t *cls, uint32_t n) {
    nib_coder local = *shared, *k = &local;     /* a local copy stays in registers */
    uint32_t w = lane_size(n), full = n / NIB_LANES;    /* rows in which every lane has an item */
    seq_ctx c[NIB_LANES] = {{0, 3}, {0, 3}, {0, 3}, {0, 3}};
    if (n > 3 * w) full = n - 3 * w; else full = 0;
    uint32_t i = 0;
    if (mode == NIB_SAFE)
        for (; i < full && nib_plenty(k, 12); i++) {
            seq_step(NIB_FAST, 0, m, k, &c[0], cls + 3 * i);
            seq_step(NIB_FAST, 1, m, k, &c[1], cls + 3 * (w + i));
            seq_step(NIB_FAST, 2, m, k, &c[2], cls + 3 * (2 * w + i));
            seq_step(NIB_FAST, 3, m, k, &c[3], cls + 3 * (3 * w + i));
        }
    for (; i < full; i++) {
        seq_step(mode, 0, m, k, &c[0], cls + 3 * i);
        seq_step(mode, 1, m, k, &c[1], cls + 3 * (w + i));
        seq_step(mode, 2, m, k, &c[2], cls + 3 * (2 * w + i));
        seq_step(mode, 3, m, k, &c[3], cls + 3 * (3 * w + i));
    }
    for (i = full; i < w; i++)
        for (unsigned j = 0; j < NIB_LANES; j++)
            if ((uint64_t)j * w + i < n) {              /* constant lanes keep nib_code cheap */
                uint8_t *q = cls + 3 * ((size_t)j * w + i);
                switch (j) {
                case 0: seq_step(mode, 0, m, k, &c[0], q); break;
                case 1: seq_step(mode, 1, m, k, &c[1], q); break;
                case 2: seq_step(mode, 2, m, k, &c[2], q); break;
                default: seq_step(mode, 3, m, k, &c[3], q);
                }
            }
    *shared = local;
}

/* Long lengths and new distances. d holds distances on both sides; recent ones are resolved here. Returns 0 on damage. */
static inline __attribute__((always_inline)) int walk_rest(const int mode, models *m, nib_coder *k, bitio *b, const uint8_t *cls, lza_seq *q, uint32_t n, uint32_t nlit, uint32_t raw) {
    uint32_t rep[3] = {1, 4, 8}, lits = 0, out = 0;
    unsigned turn = 0;
    for (uint32_t i = 0; i < n; i++, q++, cls += 3) {
        unsigned o = cls[1];
        uint32_t ll = cls[0], ml = cls[2], d;
        if (ll > 11) ll = len_rest(k, mode, m->len_x, ll, mode == NIB_ENC ? q->ll : 0);
        if (ml > 11) ml = len_rest(k, mode, m->ml_x, ml, mode == NIB_ENC ? q->ml - LZA_MIN : 0);
        ml += LZA_MIN;
        if (o < 3) {
            d = rep[o];
            if (o > 1) rep[2] = rep[1];
            if (o > 0) rep[1] = rep[0];
        } else {
            uint32_t r = 0;
            unsigned lb = o + 4;
            if (mode == NIB_ENC) lb = 31u - (unsigned)__builtin_clz(q->d), r = q->d - (1u << lb);
            if (o == 3 || o == 15) {
                unsigned v = nib_code(k, mode, 0, &m->off_small[o == 15][0], &m->off_small[o == 15][1], o == 3 ? lb : lb - 19);
                lb = o == 3 ? v : v + 19;
                if (o == 3 ? lb > 7 : lb > 30) return 0;
            }
            nib *t = m->off_top[lb];
            if (lb >= 8) {
                unsigned rest = lb - 4, top, low;       /* lanes alternate: these symbols depend only on lb */
                uint32_t mid = raw_bits(b, mode == NIB_ENC, (r & ((1u << rest) - 1)) >> 4, rest - 4);
                if (turn) top = nib_code(k, mode, 2, &t[0], &t[1], r >> rest), low = nib_code(k, mode, 3, &m->off_low[lb][0], &m->off_low[lb][1], r & 15);
                else top = nib_code(k, mode, 0, &t[0], &t[1], r >> rest), low = nib_code(k, mode, 1, &m->off_low[lb][0], &m->off_low[lb][1], r & 15);
                turn ^= 1;
                r = top << rest | mid << 4 | low;
            } else if (lb > 4) {
                unsigned top = nib_code(k, mode, 0, &t[0], &t[1], r >> (lb - 4));
                r = top << (lb - 4) | raw_bits(b, mode == NIB_ENC, r & ((1u << (lb - 4)) - 1), lb - 4);
            } else if (lb) {
                r = nib_code(k, mode, 0, &t[0], &t[1], r);
                if (r >> lb) return 0;
            }
            d = (1u << lb) + r;
            rep[2] = rep[1];
            rep[1] = rep[0];
        }
        rep[0] = d;
        if (mode != NIB_ENC) {
            if (ll > nlit - lits || ml > raw - out || ll > raw - out - ml) return 0;
            *q = (lza_seq){ll, ml, d};
        }
        lits += ll;
        out += ll + ml;
    }
    return raw - out == nlit - lits;
}

/* Side information of a literal, known before any literal is decoded: position mod 4, and whether a match precedes it. */
static void lit_info(const lza_tokens *t, const uint8_t *cls, uint32_t pos, uint8_t *inf) {
    for (uint32_t i = 0, first = 4; i <= t->nseq; i++, cls += 3) {
        uint32_t ll = i < t->nseq ? t->seq[i].ll : t->nlit - (uint32_t)(inf - t->info);
        for (uint32_t j = 0; j < ll; j++) inf[j] = (uint8_t)((pos + j) & 3);
        if (ll) inf[0] = (uint8_t)(inf[0] | first);
        inf += ll;
        if (i == t->nseq) break;
        pos += ll + t->seq[i].ml;
        first = 4u + 8u * ((cls[2] > 5) + 2u * (cls[1] > 2));
    }
}
static inline __attribute__((always_inline)) void lit_step(const int mode, const unsigned j, models *m, nib_coder *k, unsigned *prev, uint8_t *x, unsigned inf) {
    unsigned at = inf & 3, p = inf & 4 ? 256 + (inf >> 3) : *prev, w = inf & 4 ? 16 : *prev >> 4, c = mode == NIB_ENC ? *x : 0;
    unsigned h = nib_code(k, mode, j, &m->lit_hi[p], &m->lit_hi2[at][w], c >> 4);
    unsigned l = nib_code(k, mode, j, &m->lit_lo[p][h], &m->lit_lo2[h][w][at], c & 15);
    *prev = h << 4 | l;
    if (mode != NIB_ENC) *x = (uint8_t)*prev;
}
static inline __attribute__((always_inline)) void walk_lits(const int mode, models *m, nib_coder *shared, uint8_t *x, const uint8_t *inf, uint32_t n) {
    nib_coder local = *shared, *k = &local;
    uint32_t w = lane_size(n), full = n > 3 * w ? n - 3 * w : 0;
    unsigned c[NIB_LANES] = {0};
    uint32_t i = 0;
    if (mode == NIB_SAFE)
        for (; i < full && nib_plenty(k, 8); i++) {
            lit_step(NIB_FAST, 0, m, k, &c[0], x + i, inf[i]);
            lit_step(NIB_FAST, 1, m, k, &c[1], x + w + i, inf[w + i]);
            lit_step(NIB_FAST, 2, m, k, &c[2], x + 2 * w + i, inf[2 * w + i]);
            lit_step(NIB_FAST, 3, m, k, &c[3], x + 3 * w + i, inf[3 * w + i]);
        }
    for (; i < full; i++) {
        lit_step(mode, 0, m, k, &c[0], x + i, inf[i]);
        lit_step(mode, 1, m, k, &c[1], x + w + i, inf[w + i]);
        lit_step(mode, 2, m, k, &c[2], x + 2 * w + i, inf[2 * w + i]);
        lit_step(mode, 3, m, k, &c[3], x + 3 * w + i, inf[3 * w + i]);
    }
    for (i = full; i < w; i++)
        for (unsigned j = 0; j < NIB_LANES; j++) {
            size_t at = (size_t)j * w + i;
            if (at >= n) break;
            switch (j) {
            case 0: lit_step(mode, 0, m, k, &c[0], x + at, inf[at]); break;
            case 1: lit_step(mode, 1, m, k, &c[1], x + at, inf[at]); break;
            case 2: lit_step(mode, 2, m, k, &c[2], x + at, inf[at]); break;
            default: lit_step(mode, 3, m, k, &c[3], x + at, inf[at]);
            }
        }
    *shared = local;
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
    uint32_t rep[3] = {1, 4, 8};
    uint8_t *cls = t->cls;
    for (uint32_t i = 0; i < t->nseq; i++) {
        lza_seq q = t->seq[i];
        unsigned o = 0;
        while (o < 3 && q.d != rep[o]) o++;
        if (o > 1) rep[2] = rep[1];
        if (o > 0) rep[1] = rep[0];
        rep[0] = q.d;
        cls[3 * i] = (uint8_t)len_class(q.ll);
        cls[3 * i + 1] = (uint8_t)(o < 3 ? o : off_class(31u - (unsigned)__builtin_clz(q.d)));
        cls[3 * i + 2] = (uint8_t)len_class(q.ml - LZA_MIN);
    }
    walk_classes(NIB_ENC, m, &k, cls, t->nseq);
    walk_rest(NIB_ENC, m, &k, &b, cls, t->seq, t->nseq, t->nlit, raw);
    if (b.have) raw_bits(&b, 1, 0, 8 - b.have);
    if (b.bad) return 0;
    uint8_t *seq = end;
    if (t->nseq && !(seq = nib_flush(&k, b.w, end))) return 0;
    k.n = 0;
    lit_info(t, cls, start, t->info);
    walk_lits(NIB_ENC, m, &k, t->lit, t->info, t->nlit);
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
    if (t->nseq) {
        nib_open(&k, end - zs, zs);
        walk_classes(NIB_SAFE, m, &k, t->cls, t->nseq);
    }
    if (!walk_rest(NIB_SAFE, m, &k, &b, t->cls, t->seq, t->nseq, t->nlit, raw) || (t->nseq && !nib_done(&k))) return AER_E_CORRUPT;
    if (b.bad || b.p != b.end || b.have > 7 || b.acc) return AER_E_CORRUPT;
    if (t->nlit) {
        nib_open(&k, lit, zl);
        lit_info(t, t->cls, start, t->info);
        walk_lits(NIB_SAFE, m, &k, t->lit, t->info, t->nlit);
        if (!nib_done(&k)) return AER_E_CORRUPT;
    }
    return AER_OK;
}

aer_status lza_copy(const lza_tokens *t, uint8_t *base, uint32_t lo, uint32_t start, uint32_t raw) {
    uint8_t *o = base + start, *end = o + raw;
    const uint8_t *x = t->lit, *xend = x + t->nlit;
    uint32_t last = 1;
    const uint8_t *ahead = o;
    if (t->nseq > 24) {
        ahead += t->seq[0].ll;
        for (int i = 1; i < 24; i++) ahead += t->seq[i].ll + t->seq[i - 1].ml;
    }
    for (uint32_t i = 0; i <= t->nseq; i++) {
        if (i + 24 < t->nseq) {         /* where that match will start is known: the output grows by the lengths in between */
            ahead += t->seq[i + 24].ll + t->seq[i + 23].ml;
            __builtin_prefetch(ahead - t->seq[i + 24].d);
        }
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
