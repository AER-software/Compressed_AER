/* Optimal parser for LZA blocks. The index is only read, so blocks can be parsed at the same time. */
#include "parse.h"
#include <math.h>

enum { NICE = 160, LIMIT = 1 << 16, CAND = 12, SIDE = 32, WARM = 2 };

static inline uint16_t rd16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint64_t rd64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static inline uint32_t h4(const uint8_t *p, unsigned log) { return rd32(p) * 2654435761u >> (32 - log); }

static inline uint32_t match_len(const uint8_t *a, const uint8_t *b, const uint8_t *end) {
    const uint8_t *s = a;
    while (end - a >= 8) {
        uint64_t d = rd64(a) ^ rd64(b);
        if (d) return (uint32_t)(a - s) + ((uint32_t)__builtin_ctzll(d) >> 3);
        a += 8;
        b += 8;
    }
    while (a < end && *a == *b) a++, b++;
    return (uint32_t)(a - s);
}

typedef struct { uint32_t len, dist; } cand;

/* Near search: chains over 4 bytes in the last NEAR bytes, private to a parser, so that they stay in its cache. */
enum { NEAR = 1 << 19, NEAR_LOG = 16, NEAR3 = 1 << 16, LOG3 = 14, LOG7 = 15 };
typedef struct { uint32_t head[1 << NEAR_LOG], prev[NEAR], head3[1 << LOG3], head7[1 << LOG7]; } near_index;
static inline uint32_t h3(const uint8_t *p) { return (rd32(p) << 8) * 506832829u >> (32 - LOG3); }
static inline uint32_t h7(const uint8_t *p) { return (uint32_t)((rd64(p) << 8) * UINT64_C(0x9E3779B97F4A7C15) >> (64 - LOG7)); }
static inline void near_add(near_index *q, const uint8_t *x, uint32_t i) {
    uint32_t h = h4(x + i, NEAR_LOG);
    q->prev[i % NEAR] = q->head[h];
    q->head[h] = i;
    q->head3[h3(x + i)] = i;
    q->head7[h7(x + i)] = i;
}

static inline unsigned add_cand(cand *c, unsigned k, uint32_t len, uint32_t dist) {
    if (k == CAND) memmove(c, c + 1, (CAND - 1) * sizeof *c), k--;
    c[k] = (cand){len, dist};
    return k + 1;
}
/* Candidates at i with growing length and distance. */
static unsigned search(const lza_index *z, const near_index *q, uint32_t i, uint32_t end, unsigned near, unsigned far, cand *c) {
    const uint8_t *x = z->x, *e = x + end;
    if (i + 8 >= z->n || end - i < 4) return 0;
    uint32_t best = 3, p = q->head[h4(x + i, NEAR_LOG)];
    unsigned k = 0;
    uint32_t p3 = q->head3[h3(x + i)];
    if (p3 < i && i - p3 < NEAR3 && !((rd32(x + p3) ^ rd32(x + i)) << 8)) k = add_cand(c, k, 3, i - p3);
    for (; near && p < i && i - p < NEAR; near--, p = q->prev[p % NEAR]) {
        if (x[p + best] != x[i + best] || rd32(x + p) != rd32(x + i)) continue;
        uint32_t l = match_len(x + i, x + p, e);
        if (l > best) {
            k = add_cand(c, k, best = l, i - p);
            if (l >= NICE || i + l >= end) return k;
        }
    }
    p = q->head7[h7(x + i)];                            /* the latest long match, which the few steps above may miss */
    if (p < i && i - p < NEAR && (!k || i - p > c[k - 1].dist)) {
        uint32_t l = match_len(x + i, x + p, e);
        if (l > best) k = add_cand(c, k, best = l, i - p);
        if (l >= NICE || i + l >= end) return k;
    }
    /* Neighbours in the index, away from i on each side: what they share with i falls, and only one nearer than all before it counts.
       Later positions wrap to distances above 2^31. */
    cand f[2][SIDE + 1];
    unsigned n[2] = {0, 0};
    uint32_t r = z->rank[i], l = 255, d = 1u << 31;
    f[0][0] = f[1][0] = (cand){0, 0};
    for (uint32_t u = r, stop = r > far ? r - far : 0; u > stop; u--) {
        if (z->shared[u] < l) l = z->shared[u];
        if (l <= best) break;
        uint32_t t = i - z->order[u - 1];
        if (t < d) f[0][++n[0]] = (cand){l, d = t};
    }
    l = 255, d = 1u << 31;
    for (uint32_t u = r + 1, stop = z->n - r > far ? r + 1 + far : z->n; u < stop; u++) {
        if (z->shared[u] < l) l = z->shared[u];
        if (l <= best) break;
        uint32_t t = i - z->order[u];
        if (t < d) f[1][++n[1]] = (cand){l, d = t};
    }
    /* Both lists from their short, near ends; one that is no longer than a nearer one of the other side is left out. */
    while (n[0] | n[1]) {
        const cand *a = &f[0][n[0]], *b = &f[1][n[1]];
        int s = !n[0] || (n[1] && (b->len < a->len || (b->len == a->len && b->dist > a->dist)));
        cand m = s ? *b : *a, o = s ? *a : *b;
        n[s]--;
        if (o.len && o.dist <= m.dist) continue;
        if (m.len > end - i) m.len = end - i;
        if (m.len >= NICE) m.len = match_len(x + i, x + i - m.dist, e);
        if (m.len > best) k = add_cand(c, k, best = m.len, m.dist);
    }
    return k;
}

/* ---- prices, in 1/256 bit ---- */
static unsigned cls(uint32_t v) { return v < 12 ? v : v < 28 ? 12 : v < 284 ? 13 : v < 65820 ? 14 : 15; }
static const uint16_t cls_extra[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 900, 1800, 3400, 5000};
static const uint8_t len_ctx[16] = {0, 1, 2, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 7};
typedef struct {
    uint32_t hi[260][16], hi2[4][17][16], lo[4][17][16][16], len[4][16][16], off[2][4][16], ml[8][16][16], top[31][16], low[31][16];
} counts;
struct prices { uint16_t lit_hi[4][260][16], lit_lo[4][17][16][16], len[4][16][16], off[2][4][16], ml[8][16][16], top[31][16], low[31][16]; };

static uint16_t log_table[4097];        /* -log2(i / 4096) */
void lza_parse_init(void) {             /* call once before any thread starts */
    for (int i = 1; i <= 4096; i++) log_table[i] = (uint16_t)lrint((12 - log2(i)) * 256);
    log_table[0] = log_table[1];
}
static void price16(uint16_t *p, const uint32_t *c, size_t groups, const uint32_t (*prior)[16]) {
    for (size_t g = 0; g < groups; g++, p += 16, c += 16) {
        uint64_t t = 0;
        for (int i = 0; i < 16; i++) t += (uint64_t)c[i] * 16 + (prior ? (*prior)[i] : 8);
        for (int i = 0; i < 16; i++) p[i] = log_table[((uint64_t)c[i] * 16 + (prior ? (*prior)[i] : 8)) * 4096 / t];
    }
}
static void price_mean(uint16_t *p, const uint32_t *a, const uint32_t *b) {
    uint64_t ta = 128, tb = 128;
    for (int i = 0; i < 16; i++) ta += (uint64_t)a[i] * 16, tb += (uint64_t)b[i] * 16;
    for (int i = 0; i < 16; i++) p[i] = log_table[(((uint64_t)a[i] * 16 + 8) * 65536 / ta + ((uint64_t)b[i] * 16 + 8) * 65536 / tb) / 32];
}
static void make_prices(struct prices *p, const counts *c) {
    /* Literals: like the coder, the mean of a model that sees the previous byte and one that sees the position modulo 4. For the low half
       both look at the high half of the previous byte only. */
    for (int prev = 0; prev < 260; prev++)
        for (int at = 0; at < 4; at++) price_mean(p->lit_hi[at][prev], c->hi[prev], c->hi2[at][prev < 256 ? prev >> 4 : 16]);
    for (int q = 0; q < 17; q++)
        for (int h = 0; h < 16; h++) {
            uint32_t all[16];
            for (int l = 0; l < 16; l++) all[l] = c->lo[0][q][h][l] + c->lo[1][q][h][l] + c->lo[2][q][h][l] + c->lo[3][q][h][l];
            for (int at = 0; at < 4; at++) price_mean(p->lit_lo[at][q][h], all, c->lo[at][q][h]);
        }
    price16(p->len[0][0], c->len[0][0], 64, NULL);
    price16(p->off[0][0], c->off[0][0], 8, NULL);
    price16(p->ml[0][0], c->ml[0][0], 128, NULL);
    price16(p->top[0], c->top[0], 31, NULL);
    price16(p->low[0], c->low[0], 31, NULL);
}

enum { PATHS = 2, SLACK = 7 * 256 };   /* paths kept per position, with different newest distances; the second only if at most SLACK dearer */
typedef struct {
    uint32_t rep[3], ll;                /* ll: literals since the last match */
    uint8_t pm, pk;                     /* contexts left by the last match */
} node;
/* How positions are reached, the cheapest path first: by a match of way >> 1 bytes, or a literal if 0, from path way & 1 of the position before.
   dist is the newest distance. One array each: trying the lengths of a match then touches a quarter of the memory. */
typedef struct { uint32_t *price, *dist, *way; } paths;

struct lza_parser {
    node *t;                            /* (raw + 1) * PATHS */
    paths to[PATHS];                    /* raw + 1 each */
    cand *c;                            /* cached candidates */
    uint32_t *at;                       /* raw + 1: first candidate of every position */
    size_t cap;
    near_index q;
    counts cnt;
    struct prices pr;
    uint16_t of_len[8][16][NICE];   /* price of a match length, by context */
};
size_t lza_parser_memory(uint32_t raw) { return sizeof(struct lza_parser) + ((size_t)raw + 1) * (PATHS * (sizeof(node) + 3 * sizeof(uint32_t)) + sizeof(uint32_t)) + ((size_t)raw * 6 + CAND) * sizeof(cand); }
struct lza_parser *lza_parser_init(void *mem, uint32_t raw) {
    struct lza_parser *p = mem;
    p->t = (node *)(p + 1);
    p->at = (uint32_t *)(p->t + ((size_t)raw + 1) * PATHS);
    uint32_t *a = p->at + raw + 1;
    for (int k = 0; k < PATHS; k++) p->to[k] = (paths){a, a + raw + 1, a + 2 * ((size_t)raw + 1)}, a += 3 * ((size_t)raw + 1);
    p->c = (cand *)(void *)(a + (raw + 1) % 2);
    p->cap = (size_t)raw * 6;
    return p;
}

static inline unsigned off_cls(uint32_t d, unsigned *lb) { *lb = 31u - (unsigned)__builtin_clz(d); return *lb < 8 ? 3 : *lb < 19 ? *lb - 4 : 15; }
static inline uint32_t dist_price(const struct prices *p, uint32_t d) {      /* without the class symbol */
    unsigned lb;
    unsigned o = off_cls(d, &lb);
    uint32_t r = d - (1u << lb), c = o == 3 || o == 15 ? 600 : 0;
    if (lb <= 4) return c + (lb ? p->top[lb][r] : 0);
    if (lb < 8) return c + p->top[lb][r >> (lb - 4)] + (lb - 4) * 256;
    return c + p->top[lb][r >> (lb - 4)] + (lb - 8) * 256 + p->low[lb][r & 15];
}

/* Literal at i after a node: the value and context the coder will see. */
static inline uint32_t lit_price(const struct prices *p, const uint8_t *x, uint32_t i, const node *a, int sub) {
    unsigned c = x[i], prev;
    uint32_t d = a->rep[0];
    if (sub && i >= d) c = (uint8_t)(c - x[i - d]);
    if (!a->ll) {
        prev = 256 + (unsigned)(a->pm > 5) + 2u * (unsigned)(a->pk > 2);
        return p->lit_hi[i & 3][prev][c >> 4] + (uint32_t)p->lit_lo[i & 3][16][c >> 4][c & 15];
    }
    prev = x[i - 1];
    if (sub && i - 1 >= d) prev = (uint8_t)(prev - x[i - 1 - d]);
    return p->lit_hi[i & 3][prev][c >> 4] + (uint32_t)p->lit_lo[i & 3][prev >> 4][c >> 4][c & 15];
}

/* Counts of the parse in s, to price the next pass with. */
static void tally(counts *n, const uint8_t *x, uint32_t start, const lza_tokens *t, uint32_t raw) {
    memset(n, 0, sizeof *n);
    uint32_t rep[3] = {1, 4, 8}, i = start;
    unsigned pm = 0, pk = 3;
    for (uint32_t k = 0; k <= t->nseq; k++) {
        lza_seq q = k < t->nseq ? t->seq[k] : (lza_seq){start + raw - i, 0, 0};
        unsigned prev = 256 + (unsigned)(pm > 5) + 2u * (unsigned)(pk > 2);
        for (uint32_t j = 0; j < q.ll; j++, i++) {
            unsigned c = x[i];
            if (t->sub && i >= rep[0]) c = (uint8_t)(c - x[i - rep[0]]);
            unsigned high = prev > 255 ? 16 : prev >> 4;
            n->hi[prev][c >> 4]++;
            n->hi2[i & 3][high][c >> 4]++;
            n->lo[i & 3][high][c >> 4][c & 15]++;
            prev = c;
        }
        if (k == t->nseq) break;
        unsigned lc = cls(q.ll), o = 0, lb = 0, mc = cls(q.ml - LZA_MIN);
        while (o < 3 && rep[o] != q.d) o++;
        if (o > 1) rep[2] = rep[1];
        if (o > 0) rep[1] = rep[0];
        rep[0] = q.d;
        if (o == 3) {
            o = off_cls(q.d, &lb);
            uint32_t r = q.d - (1u << lb);
            if (lb <= 4) n->top[lb][r]++;
            else n->top[lb][r >> (lb - 4)]++;
            if (lb >= 8) n->low[lb][r & 15]++;
        }
        n->len[pk][pm][lc]++;
        n->off[lc > 0][pk][o]++;
        n->ml[len_ctx[o]][lc][mc]++;
        pm = mc;
        pk = o < 3 ? o : 3;
        i += q.ml;
    }
}

static void emit(lza_tokens *t, const uint8_t *x, uint32_t start, uint32_t raw, const lza_seq *seq, uint32_t n, int sub) {
    uint32_t i = start, d = 1, k = 0;
    t->sub = sub;
    t->nseq = n;
    for (uint32_t s = 0; s <= n; s++) {
        uint32_t ll = s < n ? seq[s].ll : start + raw - i;
        for (uint32_t j = 0; j < ll; j++, i++) t->lit[k++] = (uint8_t)(x[i] - (sub && i >= d ? x[i - d] : 0));
        if (s < n) i += seq[s].ml, d = seq[s].d;
    }
    t->nlit = k;
}

/* First parse: longest match unless the next position offers more, recent distance preferred. Fills the counts for the optimal one. */
static uint32_t greedy(const struct lza_parser *p, const uint8_t *x, uint32_t start, uint32_t end, lza_seq *seq) {
    uint32_t rep = 1, from = start, n = 0;
    for (uint32_t i = start; i < end;) {
        uint32_t r = i >= rep ? match_len(x + i, x + i - rep, x + end) : 0, l = 0, d = 0;
        uint32_t a = p->at[i - start], b = p->at[i - start + 1];
        if (b > a) l = p->c[b - 1].len, d = p->c[b - 1].dist;
        if (r >= 3 && r + 3 >= l) l = r, d = rep;
        else if (l >= 4 && i + 1 < end) {
            uint32_t b2 = p->at[i - start + 2];
            if (l < 32 && b2 > b && p->c[b2 - 1].len > l + 1) { i++; continue; }
        }
        if (l < 3 || (l == 4 && d > 1 << 14) || (l == 5 && d > 1 << 19)) { i++; continue; }
        seq[n++] = (lza_seq){i - from, l, d};
        i += l;
        from = i;
        rep = d;
    }
    return n;
}

/* A way to position i: the cheapest first, no two with the same newest distance. */
static inline void reach(const paths *t, uint32_t i, uint32_t price, uint32_t dist, uint32_t way) {
    int k = 0;
    if (price < t[0].price[i]) {
        if (t[0].dist[i] != dist) t[1].price[i] = t[0].price[i], t[1].dist[i] = t[0].dist[i], t[1].way[i] = t[0].way[i];
    } else if (price < t[1].price[i] && t[0].dist[i] != dist) k = 1;
    else return;
    t[k].price[i] = price, t[k].dist[i] = dist, t[k].way[i] = way;
}
/* The same for matches of from .. to bytes at position i. */
static inline void reach_all(const paths *t, uint32_t i, uint32_t from, uint32_t to, uint32_t base, const uint16_t *of_len, uint32_t dist, uint32_t way) {
    for (uint32_t k = from; k <= to; k++) reach(t, i + k, base + of_len[k], dist, k * 2 + way);
}

/* at: first candidate of position start and of those after it */
static uint32_t optimal(struct lza_parser *p, const uint32_t *at, const uint8_t *x, uint32_t start, uint32_t end, lza_seq *seq, int sub) {
    const struct prices *pr = &p->pr;
    uint32_t raw = end - start;
    node *t = p->t;
    const paths *to = p->to;
    for (int k = 0; k < PATHS; k++) memset(to[k].price, 255, ((size_t)raw + 1) * sizeof(uint32_t));
    for (int c = 0; c < 8; c++) for (int lc = 0; lc < 16; lc++) for (uint32_t k = LZA_MIN; k < NICE; k++) {
        unsigned mc = cls(k - LZA_MIN);
        p->of_len[c][lc][k] = (uint16_t)(pr->ml[c][lc][mc] + cls_extra[mc]);
    }
    to[0].price[0] = to[0].way[0] = 0;
    t[0] = (node){.rep = {1, 4, 8}, .pk = 3};
    for (uint32_t i = 0; i < raw; i++) {
        uint32_t skip = 0;
        if (to[0].price[i] == UINT32_MAX) continue; /* inside a long match */
        for (uint32_t way = 0; way < PATHS; way++) {
        node *a = &t[i * PATHS + way];
        const uint32_t price = to[way].price[i], ml = to[way].way[i] >> 1, dist = to[way].dist[i];
        if (way && (price == UINT32_MAX || price > to[0].price[i] + SLACK)) break;
        if (i) {                                        /* complete the state from the predecessor */
            const node *b = &t[(i - (ml ? ml : 1)) * PATHS + (to[way].way[i] & 1)];
            memcpy(a->rep, b->rep, sizeof a->rep);
            if (!ml) a->ll = b->ll + 1, a->pm = b->pm, a->pk = b->pk;
            else {
                unsigned o = 0;
                while (o < 3 && a->rep[o] != dist) o++;
                if (o > 1) a->rep[2] = a->rep[1];
                if (o > 0) a->rep[1] = a->rep[0];
                a->rep[0] = dist;
                a->ll = 0;
                a->pm = (uint8_t)cls(ml - LZA_MIN);
                a->pk = (uint8_t)o;
            }
        }
        uint32_t pos = start + i, left = raw - i;
        /* literal: pay the change of the run length class as the run grows */
        unsigned lc = cls(a->ll), ln = cls(a->ll + 1);
        const uint16_t *lp = pr->len[a->pk][a->pm];
        uint32_t here = lp[lc] + cls_extra[lc], next = lp[ln] + cls_extra[ln];
        uint32_t c = price + lit_price(pr, x, pos, a, sub) + next - (a->ll ? here : 0);     /* an empty run is paid by the match after it */
        if ((int32_t)c < 0) c = 0;
        reach(to, i + 1, c, a->rep[0], way);
        if (left < 2) break;

        uint32_t base = price + (a->ll ? 0 : here);
        unsigned any = lc > 0;
        /* recent distances */
        for (unsigned o = 0; o < 3; o++) {
            uint32_t d = a->rep[o];
            if (d > pos || (o == 0 && !a->ll && i) || rd16(x + pos - d) != rd16(x + pos)) continue;
            uint32_t l = match_len(x + pos, x + pos - d, x + end);
            uint32_t q = base + pr->off[any][a->pk][o];
            unsigned mc = cls(l - LZA_MIN);
            if (l >= NICE) reach(to, i + l, q + pr->ml[o][lc][mc] + cls_extra[mc], d, l * 2 + way);
            else reach_all(to, i, LZA_MIN, l, q, p->of_len[o][lc], d, way);
            if (l > skip) skip = l;
        }
        if (way) break;                                 /* from the dearer path a new distance hardly ever pays */
        /* new distances */
        uint32_t k = 3;
        for (uint32_t j = at[i]; j < at[i + 1]; j++) {
            uint32_t l = p->c[j].len, d = p->c[j].dist;
            if (l > left) l = left;
            unsigned lb, o = off_cls(d, &lb);
            uint32_t q = base + pr->off[any][a->pk][o] + dist_price(pr, d);
            unsigned mc = cls(l - LZA_MIN);
            if (l >= NICE) { if (l >= k) reach(to, i + l, q + pr->ml[len_ctx[o]][lc][mc] + cls_extra[mc], d, l * 2 + way); }
            else reach_all(to, i, k, l, q, p->of_len[len_ctx[o]][lc], d, way);
            if (l >= k) k = l + 1;
            if (l > skip) skip = l;
        }
        }
        if (skip >= NICE) {                             /* take it: only its end stays reachable */
            for (int k = 0; k < PATHS; k++) memset(to[k].price + i + 1, 255, (skip - 1) * sizeof(uint32_t));
            i += skip - 1;
        }
    }
    /* walk back, then reverse */
    uint32_t n = 0, lits = 0;
    for (uint32_t i = raw, way = 0; i;) {
        uint32_t ml = to[way].way[i] >> 1, dist = to[way].dist[i];
        way = to[way].way[i] & 1;
        if (!ml) { lits++; i--; continue; }
        if (n) seq[n - 1].ll = lits;
        lits = 0;
        seq[n++] = (lza_seq){0, ml, dist};
        i -= ml;
    }
    if (n) seq[n - 1].ll = lits;
    for (uint32_t i = 0; i < n / 2; i++) { lza_seq q = seq[i]; seq[i] = seq[n - 1 - i]; seq[n - 1 - i] = q; }
    return n;
}

static double lit_bits(const uint8_t *lit, uint32_t n) {
    uint32_t c[256] = {0};
    double b = 0;
    for (uint32_t i = 0; i < n; i++) c[lit[i]]++;
    for (int i = 0; i < 256; i++) if (c[i]) b += c[i] * log2((double)n / c[i]);
    return b;
}

void lza_parse(struct lza_parser *p, const lza_index *z, uint32_t start, uint32_t raw, unsigned near, unsigned far, unsigned passes, lza_tokens *t) {
    uint32_t end = start + raw, k = 0, last = z->n < 8 ? 0 : z->n - 8;
    memset(p->q.head, 255, sizeof p->q.head);
    memset(p->q.head3, 255, sizeof p->q.head3);
    memset(p->q.head7, 255, sizeof p->q.head7);
    for (uint32_t i = start > NEAR ? start - NEAR : 0; i < start && i < last; i++) near_add(&p->q, z->x, i);
    for (uint32_t i = 0; i < raw; i++) {
        p->at[i] = k;
        uint32_t at = start + i;
        if (at + 32 < z->n) {
            __builtin_prefetch(&z->rank[at + 32]);
            uint32_t r = z->rank[at + 16];
            __builtin_prefetch(&z->order[r]);
            __builtin_prefetch(&z->shared[r]);
        }
        unsigned n = k + CAND > p->cap ? 0 : search(z, &p->q, at, end, near, far, p->c + k);
        if (at < last) near_add(&p->q, z->x, at);
        k += n;
        if (n && p->c[k - 1].len >= NICE * 4) {         /* deep inside a long match its tail is enough */
            uint32_t l = p->c[k - 1].len, d = p->c[k - 1].dist;
            for (uint32_t j = 1; j + NICE < l; j++) { p->at[++i] = k; if (start + i < last) near_add(&p->q, z->x, start + i); if (j % 32 == 0 && k + CAND <= p->cap) p->c[k++] = (cand){l - j, d}; }
        }
    }
    p->at[raw] = k;
    uint32_t n = greedy(p, z->x, start, end, t->seq);
    emit(t, z->x, start, raw, t->seq, n, 1);
    double b1 = lit_bits(t->lit, t->nlit);
    emit(t, z->x, start, raw, t->seq, n, 0);
    /* The first literal takes its difference to the byte before the block, which is out of sight here if there is one before x. */
    int sub = (start || !z->history) && b1 < lit_bits(t->lit, t->nlit) * 0.98;
    t->sub = sub;
    tally(&p->cnt, z->x, start, t, raw);
    make_prices(&p->pr, &p->cnt);
    /* The prices of the greedy parse can be far off. They settle on a part of the block; passes over other parts keep them from fitting one. */
    uint32_t part = raw / 8;
    for (unsigned r = 0; r < WARM && part >= 4096; r++) {
        uint32_t from = part * (3 * r + 1) % (raw - part);
        n = optimal(p, p->at + from, z->x, start + from, start + from + part, t->seq, sub);
        t->nseq = n;
        emit(t, z->x, start + from, part, t->seq, n, sub);
        tally(&p->cnt, z->x, start + from, t, part);
        make_prices(&p->pr, &p->cnt);
    }
    for (unsigned r = 0; r < passes; r++) {
        if (r) {
            tally(&p->cnt, z->x, start, t, raw);
            make_prices(&p->pr, &p->cnt);
        }
        t->nseq = n = optimal(p, p->at, z->x, start, end, t->seq, sub);
    }
    emit(t, z->x, start, raw, t->seq, n, sub);
}
