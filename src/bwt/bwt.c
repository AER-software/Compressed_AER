/* Format: FORMAT.md, block type 5. The transform works on an even number of bytes N; rows are the N suffixes in order after row 0, the
   empty suffix. */
#include "bwt.h"
#include "par.h"
#include "sort.h"
#include "strong.h"
#define NIB_RATE_A 4
#define NIB_RATE_B 5
#include "lza/nib.h"

enum { SEG = 1 << 20, CHAINS = 512, GROUP = 16, HEAD = 6, MAX_SEG = BWT_MAX_RAW / SEG };

static inline void wr32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }
static inline uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* ---- runs of one segment of transformed bytes: three symbols each, high and low half of the byte and the length class ---- */
typedef struct {
    nib hi[256], hi2[8][8], lo[256][16], lo2[16][8], len[256][8], len2[8][8][2], ext[5][8][2];
} models;
/* Length minus 1: 0..10 directly, then classes with 1, 2, 3, 5 nibbles more. */
static const uint32_t run_base[5] = {11, 27, 283, 4379, UINT32_MAX};
static const uint8_t run_nibs[4] = {1, 2, 3, 5};
static const uint8_t level[16] = {0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 5, 6, 7, 7, 7};
static unsigned run_class(uint32_t v) { unsigned c = 11; if (v < 11) return v; while (v >= run_base[c - 10]) c++; return c; }

typedef struct { uint8_t p1[NIB_LANES], p2[NIB_LANES], l1[NIB_LANES], l2[NIB_LANES], seen[NIB_LANES][256]; } run_ctx;
static inline __attribute__((always_inline)) void run_step(const int mode, const unsigned n, models *m, nib_coder *k, run_ctx *c, uint8_t *sym, uint8_t *len, uint32_t w) {
    unsigned h[NIB_LANES], l[NIB_LANES], y[NIB_LANES], b[NIB_LANES];
    nib *u[NIB_LANES], *v[NIB_LANES];
    LANES(j) h[j] = mode == NIB_ENC ? sym[(size_t)w * j] >> 4 : 0, l[j] = mode == NIB_ENC ? sym[(size_t)w * j] & 15 : 0, y[j] = mode == NIB_ENC ? len[(size_t)w * j] : 0;
    LANES(j) u[j] = &m[j].hi2[c->l1[j]][c->l2[j]], v[j] = &m[j].hi[c->p1[j]];
    nib_row(k, mode, n, u, v, h);
    LANES(j) u[j] = &m[j].lo2[h[j]][c->l1[j]], v[j] = &m[j].lo[c->p1[j]][h[j]];
    nib_row(k, mode, n, u, v, l);
    LANES(j) {
        b[j] = h[j] << 4 | l[j];
        unsigned s = c->seen[j][b[j]];
        u[j] = &m[j].len2[c->l1[j]][s][c->p2[j] == b[j]], v[j] = &m[j].len[b[j]][s];
    }
    nib_row(k, mode, n, u, v, y);
    LANES(j) {
        if (mode != NIB_ENC) sym[(size_t)w * j] = (uint8_t)b[j], len[(size_t)w * j] = (uint8_t)y[j];
        c->l2[j] = c->l1[j];
        c->p2[j] = c->p1[j];
        c->p1[j] = (uint8_t)b[j];
        c->l1[j] = c->seen[j][b[j]] = level[y[j]];
    }
}
static inline __attribute__((always_inline)) void walk_runs(const int mode, models *m, nib_coder *shared, uint8_t *sym, uint8_t *len, uint32_t n) {
    nib_coder local = *shared, *k = &local;
    uint32_t w = lane_size(n), i = 0, full = n > (NIB_LANES - 1) * w ? n - (NIB_LANES - 1) * w : 0;
    run_ctx c;
    memset(&c, 0, sizeof c);
    if (mode == NIB_SAFE)
        for (; i < full && nib_plenty(k, 3 * NIB_LANES); i++) run_step(NIB_FAST, NIB_LANES, m, k, &c, sym + i, len + i, w);
    for (; i < w; i++) run_step(mode, lanes_in(n, w, i), m, k, &c, sym + i, len + i, w);
    *shared = local;
}
static inline uint32_t run_rest(nib_coder *k, const int mode, models *m, unsigned y, uint32_t v) {
    uint32_t w = v - run_base[y - 11], r = 0;
    for (unsigned i = run_nibs[y - 11]; i-- > 0;) r = r << 4 | nib_code(k, mode, i & 3, &m->ext[y - 11][i][0], &m->ext[y - 11][i][1], w >> 4 * i & 15);
    return r + run_base[y - 11];
}

/* Every lane has models of its own: lanes work on distant parts of the transform, whose statistics differ. */
typedef struct { models m[NIB_LANES]; uint8_t sym[SEG + 1], len[SEG + 1]; } seg_work;
/* Space of a coded segment: at most 6 bytes per run plus states, checked by nib_flush. */
static size_t seg_encode(seg_work *t, nib_rec *rec, uint32_t *rest, const uint8_t *l, uint32_t n, uint8_t *out) {
    uint32_t r = 0, big = 0;
    for (uint32_t i = 0; i < n; r++) {
        uint32_t j = i + 1;
        while (j < n && l[j] == l[i]) j++;
        t->sym[r] = l[i];
        t->len[r] = (uint8_t)run_class(j - i - 1);
        if (t->len[r] > 10) rest[big++] = j - i - 1;
        i = j;
    }
    nib_init(t->m, sizeof t->m);
    nib_coder k = {.rec = rec};
    walk_runs(NIB_ENC, t->m, &k, t->sym, t->len, r);
    for (uint32_t i = 0, b = 0; b < big; i++) if (t->len[i] > 10) run_rest(&k, NIB_ENC, t->m, t->len[i], rest[b++]);
    uint8_t *end = out + n, *p = n > 32 ? nib_flush(&k, out + 4, end) : NULL;
    if (!p) { memcpy(out, l, n); return n; }            /* stored: recognised by its size */
    wr32(out, r);
    memmove(out + 4, p, (size_t)(end - p));
    return 4 + (size_t)(end - p);
}
static int seg_decode(seg_work *t, const uint8_t *in, size_t z, uint8_t *l, uint32_t n) {
    if (z == n) { memcpy(l, in, n); return 1; }
    if (z > n || z < 4 + 4 * NIB_LANES) return 0;
    uint32_t r = rd32(in), at = 0;
    if (!r || r > n) return 0;
    nib_init(t->m, sizeof t->m);
    nib_coder k;
    nib_open(&k, in + 4, z - 4);
    walk_runs(NIB_SAFE, t->m, &k, t->sym, t->len, r);
    for (uint32_t i = 0; i < r; i++) {
        uint32_t v = t->len[i];
        if (v < 11 && n - at >= 16) {                   /* at least 16 bytes left, so a short run fits */
            memset(l + at, t->sym[i], 16);
            at += v + 1;
            continue;
        }
        if (v > 14) return 0;
        if (v > 10) v = run_rest(&k, NIB_SAFE, t->m, (unsigned)v, 0);
        if (v >= n - at) return 0;
        memset(l + at, t->sym[i], v + 1);
        at += v + 1;
    }
    return at == n && nib_done(&k);
}

/* ---- block ---- */
static unsigned chain_log(uint32_t n) { unsigned s = 12; while (((n - 1) >> s) >= CHAINS) s++; return s; }
static uint32_t chain_count(uint32_t n) { return ((n - 1) >> chain_log(n)) + 1; }
static uint32_t seg_count(uint32_t n) { return (n + SEG - 1) / SEG; }

typedef struct {
    const uint8_t *l, *in[MAX_SEG];
    uint8_t *out, *dst;
    uint32_t n;
    size_t z[MAX_SEG];
    seg_work *w;
    nib_rec *rec;
    uint32_t *rest;
    /* inversion */
    uint32_t prim, chains, *start, *next, *two, (*c1)[256], (*c2)[65536];
    uint16_t *fast;
    unsigned shift, clog;
    uint32_t first[64];                 /* of every range of pairs: rows in it, then its first row */
    int bad[PAR_MAX];
} block;
enum { REST = SEG / 12 + 1 };

static uint32_t seg_len(const block *b, unsigned j) { return b->n - j * SEG < SEG ? b->n - j * SEG : SEG; }
static void enc_job(void *c, unsigned j, unsigned w) {
    block *b = c;
    b->z[j] = seg_encode(&b->w[w], b->rec + (size_t)w * SEG * 4, b->rest + (size_t)w * REST, b->l + (size_t)j * SEG, seg_len(b, j), b->out + (size_t)j * SEG);
}
size_t aer_bwt_encode(const aer_allocator *a, int threads, int strong, const uint8_t *x, uint32_t raw, uint8_t *out, size_t cap) {
    if (raw < BWT_MIN_RAW || raw > BWT_MAX_RAW) return 0;
    block b = {.n = raw & ~1u};
    uint32_t n = b.n, chains = chain_count(n), segs = seg_count(n), clog = chain_log(n), k = 0;
    if (threads > PAR_MAX) threads = PAR_MAX;
    if (threads < 1) threads = 1;
    unsigned t = (unsigned)threads < segs ? (unsigned)threads : segs;
    size_t head = HEAD + 4 * (size_t)(chains - 1) + 4 * (size_t)segs, at = head, r = SIZE_MAX;
    uint32_t *sa = aer_alloc(a, (size_t)n * 4);
    uint8_t *l = NULL;
    if (cap < head) { r = 0; goto done; }
    if (!sa || !(threads > 5 ? aer_suffix_sort(a, threads, x, n, sa) || aer_induced_sort(a, x, n, sa) : aer_induced_sort(a, x, n, sa))) goto done;
    if (!(l = aer_alloc(a, (size_t)n * 2))) goto done;
    l[k++] = x[n - 1];
    wr32(out, 0);
    out[4] = raw & 1 ? x[raw - 1] : 0;
    out[5] = (uint8_t)(strong != 0);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t s = sa[i];
        if (i + 32 < n) __builtin_prefetch(x + sa[i + 32]);
        if (!(s & ((1u << clog) - 1))) wr32(s ? out + HEAD + 4 * ((size_t)(s >> clog) - 1) : out, i + 1);
        if (s) l[k++] = x[s - 1];
    }
    aer_dealloc(a, sa);
    sa = NULL;
    if (strong) {                                       /* one stream instead of segments, and no size table */
        void *m = aer_alloc(a, bwt_strong_memory());
        head -= 4 * (size_t)segs;
        if (m) {
            at = bwt_strong_encode(m, l, n, l + n, n);
            r = at && head + at <= cap ? head + at : 0;
            if (r) memcpy(out + head, l + n, at);
        }
        aer_dealloc(a, m);
        goto done;
    }
    b.l = l;
    b.out = l + n;
    b.w = aer_alloc(a, t * sizeof *b.w);
    b.rec = aer_alloc(a, t * (size_t)SEG * 4 * sizeof *b.rec);
    b.rest = aer_alloc(a, t * (size_t)REST * sizeof *b.rest);
    if (b.w && b.rec && b.rest) {
        par_for((int)t, segs, enc_job, &b);
        for (uint32_t j = 0; j < segs; j++) at += b.z[j];
        r = 0;
        if (at <= cap) {
            uint8_t *p = out + head;
            for (uint32_t j = 0; j < segs; j++) {
                wr32(out + head - 4 * (size_t)(segs - j), (uint32_t)b.z[j]);
                memcpy(p, b.out + (size_t)j * SEG, b.z[j]);
                p += b.z[j];
            }
            r = at;
        }
    }
    aer_dealloc(a, b.rest);
    aer_dealloc(a, b.rec);
    aer_dealloc(a, b.w);
done:
    aer_dealloc(a, l);
    aer_dealloc(a, sa);
    return r;
}
size_t aer_bwt_encode_memory(uint32_t n, int threads) {
    size_t t = threads < 1 ? 1 : (size_t)threads, segs = seg_count(n | 1);
    if (t > segs) t = segs;
    size_t w = t * (sizeof(seg_work) + SEG * 4 * sizeof(nib_rec) + REST * 4), sort = aer_sort_memory(n), ind = aer_induced_sort_memory(n), m = bwt_strong_memory();
    if (w < m) w = m;
    w += (size_t)n * 2;                                 /* after the sort */
    if (sort < ind) sort = ind;
    sort += (size_t)n * 4;
    if (sort < (size_t)n * 6) sort = (size_t)n * 6;
    return w > sort ? w : sort;
}

static void dec_job(void *c, unsigned j, unsigned w) {
    block *b = c;
    if (!seg_decode(&b->w[w], b->in[j], b->z[j], b->out + (size_t)j * SEG, seg_len(b, j))) b->bad[w] = 1;
}
static void hist_job(void *c, unsigned j, unsigned w) {
    block *b = c;
    const uint8_t *l = b->out + (size_t)j * SEG;
    uint32_t n = seg_len(b, j), *k = b->c1[j];
    (void)w;
    uint32_t h[4][256] = {{0}};
    uint32_t i = 0;
    for (; i + 4 <= n; i += 4) h[0][l[i]]++, h[1][l[i + 1]]++, h[2][l[i + 2]]++, h[3][l[i + 3]]++;
    for (; i < n; i++) h[0][l[i]]++;
    for (int v = 0; v < 256; v++) k[v] = h[0][v] + h[1][v] + h[2][v] + h[3][v];
}
/* Visits the rows i that follow a byte c1 = l[..] in order. Row p = LF(i) starts with c1, and the byte c0 before it makes the pair c0 c1:
   among the rows that start with this pair, the next one in order leads to row i. */
static inline __attribute__((always_inline)) void pairs(const block *b, unsigned j, const int store) {
    const uint8_t *l = b->out;
    uint32_t from = j * SEG, to = from + seg_len(b, j), prim = b->prim, *two = b->c2[j], *next = b->next, at[256];
    memcpy(at, b->c1[j], sizeof at);
    for (uint32_t k = from; k < to; k++) {
        unsigned c1 = l[k];
        uint32_t p = at[c1]++;
        if (p == prim) continue;
        uint32_t *q = &two[(unsigned)l[p - (p > prim)] << 8 | c1];
        if (store) next[*q] = k + (k >= prim);
        ++*q;
    }
}
static void count_job(void *c, unsigned j, unsigned w) { block *b = c; (void)w; memset(b->c2[j], 0, sizeof b->c2[j]); pairs(b, j, 0); }
/* From counts to starts, by ranges of pairs. */
enum { RANGE = 1024, RANGES = 65536 / RANGE };
static void total_job(void *c, unsigned g, unsigned w) {
    block *b = c;
    uint32_t sum = 0;
    (void)w;
    for (uint32_t j = 0; j < seg_count(b->n); j++) for (unsigned v = g * RANGE; v < (g + 1) * RANGE; v++) sum += b->c2[j][v];
    b->first[g] = sum;
}
static void start_job(void *c, unsigned g, unsigned w) {
    block *b = c;
    unsigned end = (unsigned)b->out[0] << 8;            /* the suffix of one byte has a row but no pair: first in its bucket */
    uint32_t sum = b->first[g];
    (void)w;
    for (unsigned v = g * RANGE; v < (g + 1) * RANGE; v++) {
        b->two[v] = v ? sum : 0;
        if (v == end) b->next[sum++] = 0;
        for (uint32_t j = 0; j < seg_count(b->n); j++) { uint32_t k = b->c2[j][v]; b->c2[j][v] = sum; sum += k; }
    }
}
static void store_job(void *c, unsigned j, unsigned w) { (void)w; pairs(c, j, 1); }
static void chain_job(void *c, unsigned g, unsigned w) {
    const block *b = c;
    const uint32_t *next = b->next, *two = b->two;
    const uint16_t *fast = b->fast;
    unsigned shift = b->shift, first = g * GROUP, m = b->chains - first < GROUP ? b->chains - first : GROUP;
    (void)w;
    uint32_t r[GROUP], len = 1u << b->clog, last = b->n - ((b->chains - 1) << b->clog);
    for (unsigned k = 0; k < m; k++) r[k] = b->start[first + k];
    uint8_t *o = b->dst + ((size_t)first << b->clog);
#define STEP(k, i) do { uint32_t p = r[k]; unsigned v = fast[p >> shift]; while (two[v + 1] <= p) v++; \
        o[((size_t)(k) << b->clog) + (i)] = (uint8_t)(v >> 8); o[((size_t)(k) << b->clog) + (i) + 1] = (uint8_t)v; r[k] = next[p]; } while (0)
    if (m == GROUP && first + m < b->chains)
        for (uint32_t i = 0; i < len; i += 2) for (unsigned k = 0; k < GROUP; k++) STEP(k, i);
    else                                                /* the last chain can be shorter */
        for (uint32_t i = 0; i < len; i += 2) for (unsigned k = 0; k < m; k++) if (first + k + 1 < b->chains || i < last) STEP(k, i);
#undef STEP
}

/* Parts of the work space, each on a cache line of its own. */
static void *take(uint8_t **p, size_t n) { void *r = *p; *p += (n + 63) & ~(size_t)63; return r; }
aer_status aer_bwt_decode(void *mem, int threads, const uint8_t *in, size_t len, uint8_t *x, uint32_t raw) {
    if (raw < BWT_MIN_RAW || raw > BWT_MAX_RAW) return AER_E_CORRUPT;
    uint32_t n = raw & ~1u, chains = chain_count(n), segs = seg_count(n);
    size_t head = HEAD + 4 * (size_t)(chains - 1) + 4 * (size_t)segs, at = head;
    if (len < HEAD || (!(raw & 1) && in[4]) || in[5] > 1) return AER_E_CORRUPT;
    int strong = in[5];
    if (strong) at = head -= 4 * (size_t)segs;
    if (len < head) return AER_E_CORRUPT;
    if (threads > PAR_MAX) threads = PAR_MAX;
    if (threads < 1) threads = 1;
    unsigned t = (unsigned)threads < segs ? (unsigned)threads : segs;
    uint32_t start[CHAINS];
    block b = {.n = n, .prim = rd32(in), .chains = chains, .start = start, .clog = chain_log(n), .dst = x};
    start[0] = b.prim;
    for (uint32_t i = 1; i < chains; i++) start[i] = rd32(in + HEAD + 4 * (size_t)(i - 1));
    for (uint32_t i = 0; i < chains; i++) if (!start[i] || start[i] > n) return AER_E_CORRUPT;
    for (uint32_t j = 0; j < segs && !strong; j++) {
        b.z[j] = rd32(in + head - 4 * (size_t)(segs - j));
        b.in[j] = in + at;
        if (b.z[j] > len - at) return AER_E_CORRUPT;
        at += b.z[j];
    }
    if (!strong && at != len) return AER_E_CORRUPT;
    while (n >> b.shift >= 1u << 17) b.shift++;
    uint8_t *place = mem;
    b.out = take(&place, n);
    b.c1 = take(&place, segs * sizeof *b.c1);
    b.c2 = take(&place, segs * sizeof *b.c2);
    b.two = take(&place, 65537 * sizeof *b.two);
    b.fast = take(&place, ((n >> b.shift) + 1) * sizeof *b.fast);
    b.w = (void *)place;                                    /* needed first, then its place goes to the table */
    b.next = (void *)place;
    if (strong && !bwt_strong_decode(b.w, in + at, len - at, b.out, n)) return AER_E_CORRUPT;
    if (!strong) par_for((int)t, segs, dec_job, &b);
    for (unsigned i = 0; i < t; i++) if (b.bad[i]) return AER_E_CORRUPT;
    par_for((int)t, segs, hist_job, &b);
    uint32_t sum = 1;                                   /* row 0 is the empty suffix */
    for (unsigned v = 0; v < 256; v++) for (uint32_t j = 0; j < segs; j++) { uint32_t k = b.c1[j][v]; b.c1[j][v] = sum; sum += k; }
    par_for((int)t, segs, count_job, &b);
    par_for((int)t, RANGES, total_job, &b);
    sum = 1;
    for (unsigned g = 0; g < RANGES; g++) { uint32_t k = b.first[g] + (g == ((unsigned)b.out[0] << 8) / RANGE); b.first[g] = sum; sum += k; }
    par_for((int)t, RANGES, start_job, &b);
    b.two[65536] = sum;                                 /* n + 1: every row but 0 has been given one entry */
    b.next[0] = 0;
    for (uint32_t p = 0, v = 0; p <= n; p += 1u << b.shift) {
        while (b.two[v + 1] <= p) v++;
        b.fast[p >> b.shift] = (uint16_t)v;
    }
    par_for((int)t, segs, store_job, &b);
    par_for(threads, (chains + GROUP - 1) / GROUP, chain_job, &b);
    if (raw & 1) x[raw - 1] = in[4];
    return AER_OK;
}
size_t aer_bwt_decode_memory(uint32_t n, int threads) {
    uint32_t segs = seg_count(n | 1);
    size_t t = threads < 1 ? 1 : (size_t)threads < segs ? (size_t)threads : segs, a = t * sizeof(seg_work) > bwt_strong_memory() ? t * sizeof(seg_work) : bwt_strong_memory(), b = ((size_t)n + 1) * 4;
    return n + segs * sizeof(uint32_t[65536 + 256]) + 65537 * 4 + ((size_t)1 << 18) + 2 + 6 * 64 + (a > b ? a : b);
}
