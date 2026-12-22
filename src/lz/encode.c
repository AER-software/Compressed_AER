/* LZ encoder state, hash-chain match finder and lazy parser (levels 1-5). */
#include "lz.h"
#include <string.h>

static const lz_tuning levels[10] = {
    {0},
    {15, 16, 4, 32, 0, 0, 0},
    {16, 17, 8, 32, 1, 0, 0},
    {17, 18, 16, 64, 1, 0, 0},
    {17, 20, 32, 96, 2, 0, 0},
    {18, 22, 64, 128, 2, 0, 0},
    {18, 24, 32, 128, 0, 1, 1},
    {19, 25, 48, 192, 0, 2, 2},
    {20, 26, 128, 512, 0, 2, 2},
    {21, 26, 256, 512, 0, 6, 3},
};

#define BIAS_LIMIT (1u << 31)

typedef struct { lz_tuning t; size_t head, links, seq, block, opt; } sizes;

static const lz_tuning *tuning_for(int level) { return &levels[level < 1 ? 1 : level > 9 ? 9 : level]; }

static sizes sizes_for(const lz_tuning *t, unsigned wlog) {
    sizes s = {.t = *t};
    if (s.t.hash_log > wlog + 1) s.t.hash_log = (uint8_t)(wlog + 1);
    if (s.t.chain_log > wlog + 1) s.t.chain_log = (uint8_t)(wlog + 1);  /* history plus the block */
    s.block = wlog < 24 ? (size_t)1 << wlog : LZ_MAX_BLOCK;
    s.head = (size_t)1 << s.t.hash_log;
    s.links = (size_t)1 << (s.t.chain_log + (s.t.arrivals != 0));  /* a tree node has two */
    s.opt = s.t.arrivals ? lz_opt_memory(&s.t, (uint32_t)s.block) : 0;
    s.seq = s.block / LZ_MIN_MATCH + 1;
    return s;
}
static size_t bytes_for(const sizes *s) {
    return sizeof(aer_lz) + s->opt + s->seq * sizeof(lz_seq) +
           (s->head + ((size_t)1 << HASH3_LOG) + s->links) * sizeof(uint32_t) + s->block;
}

size_t aer_lz_memory(int level, unsigned window_log) {
    sizes s = sizes_for(tuning_for(level), window_log);
    return bytes_for(&s);
}

aer_lz *aer_lz_new(const aer_allocator *a, int level, unsigned window_log) {
    return lz_new_tuned(a, tuning_for(level), window_log);
}
aer_lz *lz_new_tuned(const aer_allocator *a, const lz_tuning *t, unsigned window_log) {
    sizes s = sizes_for(t, window_log);
    aer_lz *z = aer_alloc(a, bytes_for(&s));
    if (!z) return NULL;
    *z = (aer_lz){.alloc = *a, .t = s.t, .bias = 1, .chain_mask = (1u << s.t.chain_log) - 1,
                  .max_block = (uint32_t)s.block};
    z->opt = z + 1;
    z->seq = (lz_seq *)((uint8_t *)z->opt + s.opt);
    z->head = (uint32_t *)(z->seq + s.seq);
    z->head3 = z->head + s.head;
    z->chain = z->head3 + ((size_t)1 << HASH3_LOG);
    z->scratch = (uint8_t *)(z->chain + s.links);
    memset(z->head, 0, (s.head + ((size_t)1 << HASH3_LOG) + s.links) * sizeof(uint32_t));
    return z;
}

void aer_lz_free(aer_lz *z) {
    if (!z) return;
    aer_allocator a = z->alloc;
    aer_dealloc(&a, z);
}

static void add_bias(aer_lz *z, uint32_t delta) {
    z->bias += delta;
    if (z->bias < BIAS_LIMIT) return;
    /* Subtract a multiple of the chain size so that chain slots stay valid. */
    uint32_t sub = (z->bias - 1) & ~z->chain_mask;
    uint32_t *stop = (uint32_t *)z->scratch;     /* the tables are contiguous */
    for (uint32_t *e = z->head; e < stop; e++) *e = *e > sub ? *e - sub : 0;
    z->bias -= sub;
}

void aer_lz_reset(aer_lz *z) {
    add_bias(z, z->top);
    z->next = z->top = 0;
    z->warm = 0;
    z->region = 0;
}

void aer_lz_slide(aer_lz *z, uint32_t delta) {
    add_bias(z, delta);
    z->next = z->next > delta ? z->next - delta : 0;
    z->top = z->top > delta ? z->top - delta : 0;
    z->region = 0;
}

/* Adds all positions before i. Requires i + 3 <= end. */
static void insert_to(aer_lz *z, const uint8_t *base, uint32_t i) {
    for (uint32_t p = z->next; p < i; p++) {
        uint32_t v = lz_read32(base + p), at = p + z->bias, *h = &z->head[hash4(z, v)];
        z->chain[at & z->chain_mask] = *h;
        *h = at;
        z->head3[hash3(v)] = at;
    }
    if (z->next < i) z->next = i;
}

typedef struct { uint32_t len, dist; int gain; } match;

/* Estimated bits saved against literals. The constants are typical costs, not derived from data. */
static inline void consider(match *m, uint32_t len, uint32_t dist, int cost) {
    int gain = (int)len * 6 - cost;
    if (gain > m->gain) *m = (match){len, dist, gain};
}
static inline int dist_cost(uint32_t d) { return 10 + (int)lz_log2(d); }

static match search(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t i, uint32_t end,
                    const uint32_t *reps) {
    match m = {0, 0, 0};
    const uint8_t *cur = base + i, *stop = base + end;
    uint32_t v = lz_read32(cur), at = i + z->bias, dead = lo + z->bias, best = 0;

    for (int r = 0; r < LZ_REPS; r++) {
        if (reps[r] > i - lo) continue;
        uint32_t len = match_len(cur - reps[r], cur, stop);
        if (len >= LZ_MIN_MATCH) consider(&m, len, reps[r], 7 + r);
        if (len > best) best = len;
    }
    if (best >= z->t.nice) return m;
    insert_to(z, base, i);

    uint32_t c = z->head3[hash3(v)];
    if (c >= dead && at - c <= HASH3_REACH) {
        uint32_t len = match_len(base + (c - z->bias), cur, stop);
        if (len >= LZ_MIN_MATCH) consider(&m, len, at - c, dist_cost(at - c));
    }
    c = z->head[hash4(z, v)];
    for (unsigned n = z->t.depth; n && c >= dead; n--) {
        const uint8_t *p = base + (c - z->bias);
        /* Later candidates are farther away, so only a longer one can improve the gain. */
        if (m.len < end - i && p[m.len] == cur[m.len] && lz_read32(p) == v) {
            uint32_t len = match_len(p, cur, stop);
            consider(&m, len, at - c, dist_cost(at - c));
            if (len >= z->t.nice) break;
        }
        if (at - c > z->chain_mask) break;      /* its link has been overwritten */
        uint32_t up = z->chain[c & z->chain_mask];
        if (up >= c) break;
        c = up;
    }
    return m;
}

uint32_t lz_parse(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end,
                  const lz_seq **out) {
    if (z->top < end) z->top = end;
    *out = z->seq;
    if (z->t.arrivals) return lz_parse_opt(z, base, lo, start, end);

    if (z->next < lo || z->next > start) z->next = lo;
    uint32_t reps[LZ_REPS], n = 0, anchor = start, i = start;
    memcpy(reps, lz_first_reps, sizeof reps);

    while (end - i >= 4) {
        match m = search(z, base, lo, i, end, reps);
        if (m.gain <= 0) {
            i += 1 + ((i - anchor) >> 8);       /* step faster through incompressible data */
            if (i > end) i = end;
            continue;
        }
        for (uint32_t k = 1; k <= z->t.lazy && m.len < z->t.nice && end - i >= 4 + k; k++) {
            match q = search(z, base, lo, i + k, end, reps);
            if (q.gain > m.gain) {
                m = q;
                i += k;
                k = 0;
            }
        }
        while (i > anchor && i - m.dist > lo && base[i - 1] == base[i - 1 - m.dist]) i--, m.len++;

        uint32_t ofv = m.dist + 2;
        for (uint32_t r = LZ_REPS; r-- > 0;)
            if (reps[r] == m.dist) ofv = r;
        lz_use_offset(reps, ofv);
        z->seq[n++] = (lz_seq){i - anchor, m.len, ofv};
        i += m.len;
        anchor = i;
    }
    /* The last three positions cannot be hashed yet; the next block inserts them. */
    if (end - start >= 4) insert_to(z, base, end - 3);
    return n;
}

size_t aer_lz_encode(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end,
                     uint8_t *dst, size_t cap) {
    const lz_seq *seq;
    uint32_t n = lz_parse(z, base, lo, start, end, &seq);
    return lz_emit(base + start, end - start, seq, n, z->scratch, dst, cap);
}

uint32_t aer_lz_split(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end) {
    return z->t.arrivals ? lz_split_opt(z, base, lo, start, end) : end;
}
