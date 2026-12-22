/* Binary-tree match finder and iterated price-based parser (levels 6-9).

   The parse is approximate. Every position keeps the few cheapest arrivals with different newest
   distances, so a recent-distance state that only pays off later can be lost, and prices come from
   the previous pass, not from the code that is finally written. */
#include "lz.h"
#include <string.h>

enum {
    UNIT = 1 << 18,         /* positions parsed at once */
    POOL = 6,               /* cached matches per position, on average */
    MAX_FOUND = 64,
    LEN_PRICES = 1 << 11,   /* match lengths with a tabulated price */
    CHUNK_LOG = 12,         /* split points are multiples of this from the region start */
    CHUNKS = UNIT >> CHUNK_LOG,
    SHORT = 16,             /* lengths up to this are all tried, */
    TAIL = 6,               /* and of longer matches the last few */
    ONE = 64,               /* price of one bit */
    BASE = 64 * ONE,        /* a path can cost less than its start by one run-length price at most */
    SLACK = 7 * ONE         /* arrivals this much above the cheapest are dropped */
};
#define NEVER UINT32_MAX

typedef struct { uint32_t len, dist; } found;

typedef struct {
    uint32_t cost;
    uint32_t len;           /* 0 = arrived by a literal */
    uint32_t ofv;
    uint32_t ll;            /* literals since the last match */
    uint32_t reps[LZ_REPS]; /* only reps[0] is valid until the position is visited */
    uint32_t from;          /* arrival index at the origin */
} arrival;

typedef struct { uint32_t lit[256], sym[3][LZ_MAX_SYM + 1]; } table;    /* all uint32_t: summed as one array */

typedef struct {
    table count, price;
    lz_seq trial[UNIT / LZ_MIN_MATCH + 1];
    uint32_t len_price[LEN_PRICES];
    uint32_t first[UNIT + 1];       /* matches of begin + i: pool[first[i] .. first[i+1]) */
    uint32_t begin;                 /* the searched region is valid if z->region != 0 */
    table chunk[CHUNKS], sum;
    int planned;                    /* chunk and cut describe this region */
    uint8_t cut[CHUNKS + 1];        /* a block ends before this chunk */
} work;

static uint32_t unit_for(uint32_t max_block) { return max_block < UNIT ? max_block : UNIT; }

/* work, then arrivals, then the match pool */
size_t lz_opt_memory(const lz_tuning *t, uint32_t max_block) {
    size_t unit = unit_for(max_block);
    return sizeof(work) + (unit + 1) * t->arrivals * sizeof(arrival) +
           (unit * POOL + 2 * MAX_FOUND) * sizeof(found);
}

/* Reports matches of increasing length, each with its smallest distance, and adds i to the tree if
   `add`. Requires i + 4 <= end, and i + nice <= end to add: the tree is ordered by the first `nice`
   bytes, and the search skips common prefixes that only exist if that order is exact. */
static unsigned tree_search(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t i, uint32_t end,
                            int add, found *out) {
    const uint8_t *cur = base + i, *stop = base + end;
    if (end - i > z->t.nice) stop = cur + z->t.nice;
    uint32_t limit = (uint32_t)(stop - cur), v = lz_read32(cur);
    uint32_t at = i + z->bias, dead = lo + z->bias, best = LZ_MIN_MATCH - 1;
    uint32_t *h3 = &z->head3[hash3(v)], *h = &z->head[hash4(z, v)], c = *h3;
    unsigned n = 0;

    if (out && c >= dead && at - c <= HASH3_REACH) {
        uint32_t len = match_len(base + (c - z->bias), cur, stop);
        if (len > best) out[n++] = (found){best = len, at - c};
    }
    c = *h;
    if (add) *h = *h3 = at;

    uint32_t drop[2], *node = &z->chain[2 * (at & z->chain_mask)];
    uint32_t *less = add ? node : &drop[0], *more = add ? node + 1 : &drop[1];
    uint32_t len_less = 0, len_more = 0;    /* common prefix with everything on that side */
    for (unsigned d = z->t.depth;; d--) {
        if (d == 0 || c < dead || at - c > z->chain_mask) {
            *less = *more = 0;
            break;
        }
        uint32_t *child = &z->chain[2 * (c & z->chain_mask)];
        const uint8_t *p = base + (c - z->bias);
        uint32_t len = len_less < len_more ? len_less : len_more;
        len += match_len(p + len, cur + len, stop);
        if (out && len > best) {
            best = len;
            if (n < MAX_FOUND) out[n++] = (found){len, at - c};
        }
        if (len == limit) {     /* equal as far as we look: i takes over its place */
            *less = child[0];
            *more = child[1];
            break;
        }
        if (p[len] < cur[len]) {
            *less = c;
            less = add ? child + 1 : less;
            c = child[1];
            len_less = len;
        } else {
            *more = c;
            more = add ? child : more;
            c = child[0];
            len_more = len;
        }
    }
    if (n) {    /* the tree compares up to `nice` bytes only */
        found *m = &out[n - 1];
        if (m->len == z->t.nice)
            m->len += match_len(cur + m->len - m->dist, cur + m->len, base + end);
    }
    return n;
}

/* log2(v) * ONE, within 0.01 bits. Integers only, so every platform makes the same choices. */
static uint32_t log2_fixed(uint32_t v) {
    unsigned n = lz_log2(v);
    uint32_t f = (uint32_t)(((uint64_t)v << 16 >> n) - 65536);
    f += (uint32_t)((uint64_t)f * (65536 - f) / 65536 * 22 / 64);
    return n * ONE + (f * ONE >> 16);
}

/* Code lengths for symbols in use, an entropy estimate for the others. */
static void set_prices(uint32_t *price, const uint32_t *count, unsigned n, int extra) {
    uint32_t total = 0, distinct = 0;
    uint8_t len[256];
    for (unsigned s = 0; s < n; s++) total += count[s], distinct += count[s] != 0;
    uint32_t absent = log2_fixed(total + 1) + ONE;
    if (absent > LZ_MAX_CODE * ONE) absent = LZ_MAX_CODE * ONE;
    if (distinct > 1) lz_code_lengths(count, n, len);
    for (unsigned s = 0; s < n; s++) {
        uint32_t p = !count[s] ? absent : distinct > 1 ? len[s] * (uint32_t)ONE : ONE / 4;
        price[s] = p + (extra ? lz_bucket_bits(s) * ONE : 0);
    }
}
static void set_all_prices(work *w, const table *t) {
    set_prices(w->price.lit, t->lit, 256, 0);
    for (int k = 0; k < 3; k++) set_prices(w->price.sym[k], t->sym[k], LZ_MAX_SYM + 1, 1);
}
/* Guesses for the first pass of a stream. */
static void cold_counts(work *w, const uint8_t *p, uint32_t n) {
    memset(&w->count, 0, sizeof w->count);
    for (uint32_t i = 0; i < n; i++) w->count.lit[p[i]]++;
    for (unsigned s = 0; s <= LZ_MAX_SYM; s++) {
        w->count.sym[0][s] = 4096u >> (s < 12 ? s / 2 : 6 + (s - 12) / 5);
        w->count.sym[1][s] = 4096u >> (s < 12 ? s / 3 : 4 + (s - 12) / 5);
        w->count.sym[2][s] = s < 3 ? 512u >> s : 64;
    }
}

static inline uint32_t len_price(const work *w, uint32_t len) {
    return len < LEN_PRICES ? w->len_price[len] : w->price.sym[1][lz_bucket(len - LZ_MIN_MATCH)];
}

/* Keeps a[0..k) sorted by cost with distinct newest distances. */
static inline void arrive(arrival *a, unsigned k, uint32_t cost, uint32_t len, uint32_t ofv,
                          uint32_t dist, uint32_t from) {
    if (cost >= a[k - 1].cost) return;
    unsigned at = 0, last;
    while (a[at].cost <= cost) {
        if (a[at].reps[0] == dist) return;
        at++;
    }
    for (last = at; last < k - 1 && a[last].cost != NEVER && a[last].reps[0] != dist; last++) {}
    for (; last > at; last--) a[last] = a[last - 1];
    a[at].cost = cost;
    a[at].len = len;
    a[at].ofv = ofv;
    a[at].reps[0] = dist;
    a[at].from = from;
}

/* Arrivals for lengths l..len of one match. */
static inline void arrive_all(const work *w, arrival *here, unsigned k, uint32_t cost, uint32_t l,
                              uint32_t len, uint32_t ofv, uint32_t dist, uint32_t from) {
    for (; l <= len; l++) {
        if (l > SHORT && l + TAIL < len) l = len - TAIL;
        arrive(here + (size_t)l * k, k, cost + len_price(w, l), l, ofv, dist, from);
    }
}

/* Parses base[start..start+n) from the given state with k arrivals per position. Leaves the arrivals to be traced back. */
static void run_pass(const aer_lz *z, work *w, arrival *a, unsigned k, const found *pool, const uint8_t *base,
                     uint32_t lo, uint32_t start, uint32_t n, uint32_t ll, const uint32_t *reps) {
    const uint32_t *pl = w->price.sym[0], *po = w->price.sym[2];
    const uint32_t *first = w->first + (start - w->begin);
    for (uint32_t len = LZ_MIN_MATCH; len < LEN_PRICES; len++)
        w->len_price[len] = w->price.sym[1][lz_bucket(len - LZ_MIN_MATCH)];
    for (size_t i = 0; i < (size_t)(n + 1) * k; i++) a[i].cost = NEVER;
    a[0] = (arrival){BASE, 0, 0, ll, {reps[0], reps[1], reps[2]}, 0};

    for (uint32_t i = 0; i < n;) {
        arrival *here = a + (size_t)i * k;
        const uint8_t *cur = base + start + i;
        const found *m = pool + first[i], *m_end = pool + first[i + 1];
        uint32_t room = n - i, far = 0, tried[8 * LZ_REPS];
        unsigned ntried = 0;

        for (unsigned j = 0; j < k && here[j].cost != NEVER; j++) {
            arrival *s = &here[j];
            if (s->cost > here[0].cost + SLACK) break;
            if (i) {        /* complete the state from its origin */
                const arrival *f = s->len ? &here[-(ptrdiff_t)s->len * k + s->from]
                                          : &here[-(ptrdiff_t)k + s->from];
                memcpy(s->reps, f->reps, sizeof s->reps);
                if (s->len) lz_use_offset(s->reps, s->ofv);
                s->ll = s->len ? 0 : f->ll + 1;
            }
            /* The price of the run length is charged as the run grows. */
            uint32_t run = pl[lz_bucket(s->ll)];
            arrive(here + k, k, s->cost + w->price.lit[*cur] + pl[lz_bucket(s->ll + 1)] - run, 0, 0,
                   s->reps[0], j);

            for (uint32_t r = 0; r < LZ_REPS; r++) {
                uint32_t d = s->reps[r];
                if (d > start + i - lo || room < LZ_MIN_MATCH) continue;
                unsigned t = 0;         /* a cheaper arrival has already used this distance */
                while (t < ntried && tried[t] != d) t++;
                if (t < ntried) continue;
                tried[ntried++] = d;
                uint32_t len = match_len(cur - d, cur, cur + room);
                if (len < LZ_MIN_MATCH) continue;
                uint32_t c = s->cost + po[r] + pl[0], l = LZ_MIN_MATCH;
                if (len >= z->t.nice) {
                    l = len;
                    if (len > far) far = len;
                }
                arrive_all(w, here, k, c, l, len, r, d, j);
            }
        }
        for (uint32_t l = LZ_MIN_MATCH; m < m_end; m++) {
            uint32_t len = m->len < room ? m->len : room;
            if (m->dist > start + i - lo) continue;     /* lo can move within a region */
            uint32_t c = here[0].cost + po[lz_bucket(m->dist + 2)] + pl[0];
            if (len >= z->t.nice) {
                l = len;
                if (len > far) far = len;
            }
            arrive_all(w, here, k, c, l, len, m->dist + 2, m->dist, 0);
            if (len >= l) l = len + 1;
        }
        i += far ? far : 1;     /* a very long match is taken without looking inside it */
    }
}

/* Writes the best path to q and its statistics to w->count. */
static uint32_t trace(work *w, const arrival *a, unsigned k, const uint8_t *cur, uint32_t n,
                      uint32_t ll, lz_seq *q, uint32_t *tail) {
    uint32_t count = 0, i = n, from = 0;
    memset(&w->count, 0, sizeof w->count);
    *tail = 0;
    uint32_t *run = tail;           /* literal run that follows the match found next */
    while (i > 0) {
        const arrival *s = &a[(size_t)i * k + from];
        from = s->from;
        if (s->len == 0) {
            i--;
            w->count.lit[cur[i]]++;
            ++*run;
            continue;
        }
        i -= s->len;
        q[count] = (lz_seq){0, s->len, s->ofv};
        run = &q[count++].ll;
    }
    *run += ll;
    for (uint32_t x = 0, y = count; x + 1 < y; x++) {
        lz_seq t = q[x];
        q[x] = q[--y];
        q[y] = t;
    }
    for (uint32_t x = 0; x < count; x++) {
        w->count.sym[0][lz_bucket(q[x].ll)]++;
        w->count.sym[1][lz_bucket(q[x].ml - LZ_MIN_MATCH)]++;
        w->count.sym[2][lz_bucket(q[x].ofv)]++;
    }
    return count;
}

/* The split plan and all but the last pass only settle the prices. */
static unsigned early_arrivals(const aer_lz *z) { return z->t.arrivals < 2 ? z->t.arrivals : 2; }
static arrival *arrivals_of(const aer_lz *z) { return (arrival *)((work *)z->opt + 1); }
static found *pool_of(const aer_lz *z) {
    return (found *)(arrivals_of(z) + (size_t)(unit_for(z->max_block) + 1) * z->t.arrivals);
}

/* Tree results for p in out[0..n), preceded by matches at positions from `from` on, which are not in
   the tree yet. Those are nearer, so tree results only count if they are longer. */
static unsigned add_recent(const uint8_t *base, uint32_t from, uint32_t p, uint32_t end, found *out,
                           unsigned n) {
    found near[MAX_FOUND], *t = out;
    unsigned k = 0;
    uint32_t best = LZ_MIN_MATCH - 1;
    for (uint32_t d = 1; d <= p - from && best < end - p; d++) {
        if (base[p - d + best] != base[p + best]) continue;
        uint32_t len = match_len(base + p - d, base + p, base + end);
        if (len <= best) continue;
        if (k == MAX_FOUND) k--;
        near[k++] = (found){best = len, d};
    }
    while (n && t->len <= best) t++, n--;
    memmove(out + k, t, n * sizeof *t);
    memcpy(out, near, k * sizeof *near);
    return k + n;
}

/* Searches base[start..start+n) and caches all matches; they may extend up to end. */
static void search_region(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t n,
                          uint32_t end) {
    work *w = z->opt;
    found *pool = pool_of(z);
    const uint32_t ready = end >= z->t.nice ? end - z->t.nice + 1 : 0;     /* add only before this */
    const uint32_t full = unit_for(z->max_block) * POOL;
    uint32_t used = 0, skip = 0, skip_dist = 0;

    if (z->next < lo) z->next = lo;
    for (; z->next < start && z->next < ready; z->next++) tree_search(z, base, lo, z->next, end, 1, NULL);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p = start + i;
        int add = p == z->next && p < ready;
        w->first[i] = used;
        if (end - p < LZ_MIN_MATCH) continue;
        if (i < skip) {     /* inside a long match: its rest, as a block may begin here */
            if (add) tree_search(z, base, lo, p, end, 1, NULL);
            if (used < full && skip - i >= LZ_MIN_MATCH) pool[used++] = (found){skip - i, skip_dist};
        } else {
            unsigned got = end - p < 4 ? 0 : tree_search(z, base, lo, p, end, add, pool + used);
            if (z->next < p) got = add_recent(base, z->next, p, end, pool + used, got);
            if (got && pool[used + got - 1].len >= z->t.nice) {
                skip = i + pool[used + got - 1].len;
                skip_dist = pool[used + got - 1].dist;
            }
            if (used + got > full) {    /* keep the longest match only, then none */
                pool[used] = pool[used + got - 1];
                got = used < full;
            }
            used += got;
        }
        if (add) z->next = p + 1;
    }
    w->first[n] = used;
    w->begin = start;
    w->planned = 0;
    z->region = start + n;
    if (z->top < start + n) z->top = start + n;
}

static void warm_up(aer_lz *z, const uint8_t *p, uint32_t n) {
    work *w = z->opt;
    if (z->warm) return;
    cold_counts(w, p, n);
    set_all_prices(w, &w->count);
    z->warm = 1;
}

/* Estimated payload bits * ONE of the statistics in t, with its tables. */
static uint64_t estimate(const table *t) {
    const uint32_t *c = t->lit;
    uint64_t cost = 0;
    for (int k = 0; k < 4; k++) {
        unsigned n = k ? LZ_MAX_SYM + 1 : 256;
        uint32_t total = 0;
        if (k) c = t->sym[k - 1];
        for (unsigned s = 0; s < n; s++) {
            if (!c[s]) continue;
            total += c[s];
            cost += 5 * ONE;        /* about one nibble in the table */
            cost -= (uint64_t)c[s] * log2_fixed(c[s]);
            if (k) cost += (uint64_t)c[s] * lz_bucket_bits(s) * ONE;
        }
        if (total) cost += (uint64_t)total * log2_fixed(total);
    }
    return cost;
}

static void add_table(table *to, const table *t) {
    uint32_t *a = to->lit;
    const uint32_t *b = t->lit;
    for (size_t s = 0; s < sizeof *to / sizeof *a; s++) a[s] += b[s];
}
/* Prices from the trial parse behind the split plan. */
static void sum_chunks(work *w, uint32_t pos, uint32_t n) {
    memset(&w->sum, 0, sizeof w->sum);
    for (uint32_t p = pos - w->begin; p < pos - w->begin + n; p += 1u << CHUNK_LOG)
        add_table(&w->sum, &w->chunk[p >> CHUNK_LOG]);
    set_all_prices(w, &w->sum);
}

uint32_t lz_parse_opt(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end) {
    work *w = z->opt;
    const uint32_t unit = unit_for(z->max_block);
    arrival *a = arrivals_of(z);
    uint32_t reps[LZ_REPS], total = 0, ll = 0;
    memcpy(reps, lz_first_reps, sizeof reps);

    for (uint32_t pos = start; pos < end;) {
        if (pos >= z->region || pos < w->begin)
            search_region(z, base, lo, pos, end - pos < unit ? end - pos : unit, end);
        uint32_t n = (end < z->region ? end : z->region) - pos, count = 0, tail = 0;
        if (pos == start && w->planned) sum_chunks(w, pos, n);
        else warm_up(z, base + pos, n);
        uint64_t best = UINT64_MAX;
        for (unsigned pass = 0; pass < z->t.passes; pass++) {
            uint32_t t, c;
            unsigned k = pass + 1 < z->t.passes ? early_arrivals(z) : z->t.arrivals;
            run_pass(z, w, a, k, pool_of(z), base, lo, pos, n, ll, reps);
            c = trace(w, a, k, base + pos, n, ll, w->trial, &t);
            uint64_t size = estimate(&w->count);
            if (size < best) {
                best = size;
                count = c;
                tail = t;
                memcpy(z->seq + total, w->trial, c * sizeof w->trial[0]);
            }
            set_all_prices(w, &w->count);
        }
        for (uint32_t i = 0; i < count; i++) lz_use_offset(reps, z->seq[total + i].ofv);
        total += count;
        pos += n;
        ll = tail;
        if (count && tail == 0) {       /* a match cut off by the end of the unit */
            uint32_t more = match_len(base + pos - reps[0], base + pos, base + end);
            z->seq[total - 1].ml += more;
            pos += more;
        }
    }
    return total;
}

/* Cheapest partition of the region into runs of chunks, from the statistics of one trial parse. */
static void plan_cuts(aer_lz *z, const uint8_t *base, uint32_t n, uint32_t nseq) {
    work *w = z->opt;
    const unsigned chunks = (n + (1u << CHUNK_LOG) - 1) >> CHUNK_LOG;
    uint64_t best[CHUNKS + 1];
    uint8_t from[CHUNKS + 1];

    memset(w->chunk, 0, chunks * sizeof w->chunk[0]);
    uint32_t pos = 0;
    for (uint32_t i = 0; i <= nseq; i++) {
        uint32_t stop = i < nseq ? pos + z->seq[i].ll : n;
        for (; pos < stop; pos++) w->chunk[pos >> CHUNK_LOG].lit[base[w->begin + pos]]++;
        if (i == nseq) break;
        table *t = &w->chunk[pos >> CHUNK_LOG];
        t->sym[0][lz_bucket(z->seq[i].ll)]++;
        t->sym[1][lz_bucket(z->seq[i].ml - LZ_MIN_MATCH)]++;
        t->sym[2][lz_bucket(z->seq[i].ofv)]++;
        pos += z->seq[i].ml;
    }
    best[0] = 0;
    for (unsigned j = 1; j <= chunks; j++) best[j] = UINT64_MAX;
    for (unsigned i = 0; i < chunks; i++) {
        memset(&w->sum, 0, sizeof w->sum);
        for (unsigned j = i + 1; j <= chunks; j++) {
            add_table(&w->sum, &w->chunk[j - 1]);
            /* 40 bytes: headers, a cut match and the restart of the recent distances */
            uint64_t cost = best[i] + estimate(&w->sum) + 40 * 8 * ONE;
            if (cost < best[j]) best[j] = cost, from[j] = (uint8_t)i;
        }
    }
    memset(w->cut, 0, sizeof w->cut);
    for (unsigned j = chunks; j > 0; j = from[j]) w->cut[j] = 1;
    w->planned = 1;
}

uint32_t lz_split_opt(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end) {
    work *w = z->opt;
    if (start >= z->region || start < w->begin) {
        const uint32_t unit = unit_for(z->max_block);
        uint32_t n = end - start < unit ? end - start : unit, tail;
        search_region(z, base, lo, start, n, end);
        warm_up(z, base + start, n);
        uint32_t nseq = 0;
        for (int pass = 0; pass < 1 + (z->t.passes > 2); pass++) {
            run_pass(z, w, arrivals_of(z), early_arrivals(z), pool_of(z), base, lo, start, n, 0, lz_first_reps);
            nseq = trace(w, arrivals_of(z), early_arrivals(z), base + start, n, 0, z->seq, &tail);
            set_all_prices(w, &w->count);
        }
        plan_cuts(z, base, n, nseq);
    }
    unsigned j = ((start - w->begin) >> CHUNK_LOG) + 1;
    while (!w->cut[j]) j++;
    uint32_t cut = w->begin + (j << CHUNK_LOG);
    return cut < z->region ? cut : z->region;
}
