/* LZ encoder state, hash-chain match finder and lazy parser. */
#include "lz.h"
#include <string.h>

typedef struct {
    uint8_t hash_log, chain_log;    /* upper limits, reduced for small windows */
    uint16_t depth;                 /* chain candidates per search */
    uint16_t nice;                  /* a match this long ends the search */
    uint8_t lazy;                   /* positions of lookahead */
} tuning;

static const tuning levels[10] = {
    {0},
    {15, 16, 4, 32, 0},
    {16, 17, 8, 32, 1},
    {17, 18, 16, 64, 1},
    {17, 20, 32, 96, 2},
    {18, 22, 64, 128, 2},
    {18, 23, 128, 256, 2},
    {19, 24, 256, 512, 2},
    {20, 25, 512, 1024, 2},
    {20, 27, 1024, 2048, 2},
};

enum { HASH3_LOG = 14, HASH3_REACH = 1 << 12 };

/* Tables hold position + bias, so slide and reset only change bias. An entry below lo + bias is
   dead, and 0 is always dead because bias >= 1. */
struct aer_lz {
    aer_allocator alloc;
    tuning t;
    uint32_t bias;
    uint32_t next;          /* first position not yet in the tables */
    uint32_t top;           /* end of the last block */
    uint32_t chain_mask;
    uint32_t *head, *head3, *chain;
    lz_seq *seq;
    uint8_t *scratch;
};
#define BIAS_LIMIT (1u << 31)

typedef struct { tuning t; size_t head, chain, seq, block; } sizes;

static sizes sizes_for(int level, unsigned wlog) {
    sizes s = {.t = levels[level < 1 ? 1 : level > 9 ? 9 : level]};
    if (s.t.hash_log > wlog + 1) s.t.hash_log = (uint8_t)(wlog + 1);
    if (s.t.chain_log > wlog + 1) s.t.chain_log = (uint8_t)(wlog + 1);  /* history plus the block */
    s.block = wlog < 24 ? (size_t)1 << wlog : LZ_MAX_BLOCK;
    s.head = (size_t)1 << s.t.hash_log;
    s.chain = (size_t)1 << s.t.chain_log;
    s.seq = s.block / LZ_MIN_MATCH + 1;
    return s;
}
static size_t bytes_for(const sizes *s) {
    return sizeof(aer_lz) + s->seq * sizeof(lz_seq) +
           (s->head + ((size_t)1 << HASH3_LOG) + s->chain) * sizeof(uint32_t) + s->block;
}

size_t aer_lz_memory(int level, unsigned window_log) {
    sizes s = sizes_for(level, window_log);
    return bytes_for(&s);
}

aer_lz *aer_lz_new(const aer_allocator *a, int level, unsigned window_log) {
    sizes s = sizes_for(level, window_log);
    aer_lz *z = aer_alloc(a, bytes_for(&s));
    if (!z) return NULL;
    *z = (aer_lz){.alloc = *a, .t = s.t, .bias = 1, .chain_mask = (uint32_t)(s.chain - 1)};
    z->seq = (lz_seq *)(z + 1);
    z->head = (uint32_t *)(z->seq + s.seq);
    z->head3 = z->head + s.head;
    z->chain = z->head3 + ((size_t)1 << HASH3_LOG);
    z->scratch = (uint8_t *)(z->chain + s.chain);
    memset(z->head, 0, (s.head + ((size_t)1 << HASH3_LOG) + s.chain) * sizeof(uint32_t));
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
    uint32_t *stop = z->chain + z->chain_mask + 1;
    for (uint32_t *e = z->head; e < stop; e++) *e = *e > sub ? *e - sub : 0;
    z->bias -= sub;
}

void aer_lz_reset(aer_lz *z) {
    add_bias(z, z->top);
    z->next = z->top = 0;
}

void aer_lz_slide(aer_lz *z, uint32_t delta) {
    add_bias(z, delta);
    z->next = z->next > delta ? z->next - delta : 0;
    z->top = z->top > delta ? z->top - delta : 0;
}

static inline uint32_t hash4(const aer_lz *z, uint32_t v) {
    return (v * 2654435761u) >> (32 - z->t.hash_log);
}
static inline uint32_t hash3(uint32_t v) { return ((v << 8) * 506832829u) >> (32 - HASH3_LOG); }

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

static inline uint32_t match_len(const uint8_t *a, const uint8_t *b, const uint8_t *end) {
    const uint8_t *s = b;
    while (end - b >= 8) {
        uint64_t x = lz_read64(a) ^ lz_read64(b);
        if (x) return (uint32_t)(b - s) + ((unsigned)__builtin_ctzll(x) >> 3);
        a += 8;
        b += 8;
    }
    while (b < end && *a == *b) a++, b++;
    return (uint32_t)(b - s);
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
    uint32_t reps[LZ_REPS], n = 0, anchor = start, i = start;
    memcpy(reps, lz_first_reps, sizeof reps);
    if (z->next < lo || z->next > start) z->next = lo;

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
    z->top = end;
    *out = z->seq;
    return n;
}

size_t aer_lz_encode(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end,
                     uint8_t *dst, size_t cap) {
    const lz_seq *seq;
    uint32_t n = lz_parse(z, base, lo, start, end, &seq);
    return lz_emit(base + start, end - start, seq, n, z->scratch, dst, cap);
}
