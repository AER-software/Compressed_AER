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
    KEEP = 64,              /* the last positions of a block enter the tree with the next block */
    SHORT = 48,             /* lengths up to this are all tried, */
    TAIL = 12,              /* and of longer matches the last few */
    ONE = 64                /* price of one bit */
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

typedef struct { uint32_t lit[256], sym[3][LZ_MAX_SYM + 1]; } table;

typedef struct {
    table count, price;
    uint32_t len_price[LEN_PRICES];
    uint32_t first[UNIT + 1];       /* matches of position i: pool[first[i] .. first[i+1]) */
} work;

static uint32_t unit_for(uint32_t max_block) { return max_block < UNIT ? max_block : UNIT; }

/* work, then arrivals, then the match pool */
size_t lz_opt_memory(const lz_tuning *t, uint32_t max_block) {
    size_t unit = unit_for(max_block);
    return sizeof(work) + (unit + 1) * t->arrivals * sizeof(arrival) +
           (unit * POOL + MAX_FOUND) * sizeof(found);
}

/* Reports matches of increasing length, each with its smallest distance, and adds i to the tree if
   `add`. Requires i + 4 <= end. */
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

static void set_prices(uint32_t *price, const uint32_t *count, unsigned n, int extra) {
    uint32_t total = 0;
    for (unsigned s = 0; s < n; s++) total += count[s];
    uint32_t top = log2_fixed(total + 1), most = LZ_MAX_CODE * ONE;
    for (unsigned s = 0; s < n; s++) {
        uint32_t p = count[s] ? top - log2_fixed(count[s]) : top + ONE;
        if (p > most) p = most;
        if (p < ONE / 4) p = ONE / 4;
        price[s] = p + (extra ? lz_bucket_bits(s) * ONE : 0);
    }
}
static void update_prices(work *w) {
    set_prices(w->price.lit, w->count.lit, 256, 0);
    for (int k = 0; k < 3; k++) set_prices(w->price.sym[k], w->count.sym[k], LZ_MAX_SYM + 1, 1);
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

/* Parses base[start..start+n) from the given state. Leaves the arrivals to be traced back. */
static void run_pass(const aer_lz *z, work *w, arrival *a, const found *pool, const uint8_t *base,
                     uint32_t lo, uint32_t start, uint32_t n, uint32_t ll, const uint32_t *reps) {
    const unsigned k = z->t.arrivals;
    const uint32_t *pl = w->price.sym[0], *po = w->price.sym[2];
    for (uint32_t len = LZ_MIN_MATCH; len < LEN_PRICES; len++)
        w->len_price[len] = w->price.sym[1][lz_bucket(len - LZ_MIN_MATCH)];
    for (size_t i = 0; i < (size_t)(n + 1) * k; i++) a[i].cost = NEVER;
    a[0] = (arrival){0, 0, 0, ll, {reps[0], reps[1], reps[2]}, 0};

    for (uint32_t i = 0; i < n;) {
        arrival *here = a + (size_t)i * k;
        const uint8_t *cur = base + start + i;
        const found *m = pool + w->first[i], *m_end = pool + w->first[i + 1];
        uint32_t room = n - i, far = 0, tried[8 * LZ_REPS];
        unsigned ntried = 0;

        for (unsigned j = 0; j < k && here[j].cost != NEVER; j++) {
            arrival *s = &here[j];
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
static uint32_t trace(const aer_lz *z, work *w, const arrival *a, const uint8_t *cur, uint32_t n,
                      uint32_t ll, lz_seq *q, uint32_t *tail) {
    const unsigned k = z->t.arrivals;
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

uint32_t lz_parse_opt(aer_lz *z, const uint8_t *base, uint32_t lo, uint32_t start, uint32_t end) {
    work *w = z->opt;
    const uint32_t unit = unit_for(LZ_MAX_BLOCK < z->max_block ? LZ_MAX_BLOCK : z->max_block);
    arrival *a = (arrival *)(w + 1);
    found *pool = (found *)(a + (size_t)(unit + 1) * z->t.arrivals);
    const uint32_t last = end - start > KEEP ? end - KEEP : start;  /* added to the tree before this */
    uint32_t reps[LZ_REPS], total = 0, ll = 0;
    memcpy(reps, lz_first_reps, sizeof reps);

    for (uint32_t p = z->next; p < start; p++) tree_search(z, base, lo, p, end, 1, NULL);
    if (z->next < start) z->next = start;

    for (uint32_t pos = start; pos < end;) {
        uint32_t n = end - pos < unit ? end - pos : unit, used = 0, skip = 0;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t p = pos + i;
            int add = p < last && p >= z->next;
            w->first[i] = used;
            if (end - p < 4) continue;
            if (i < skip) {
                if (add) tree_search(z, base, lo, p, end, 1, NULL);
            } else {
                unsigned got = tree_search(z, base, lo, p, end, add, pool + used);
                if (got && pool[used + got - 1].len >= z->t.nice) skip = i + pool[used + got - 1].len;
                if (used + got > unit * POOL) {     /* full: keep the longest match only */
                    pool[used] = pool[used + got - 1];
                    got = used < unit * POOL;
                }
                used += got;
            }
            if (add) z->next = p + 1;
        }
        w->first[n] = used;

        if (!z->warm) {
            cold_counts(w, base + pos, n);
            update_prices(w);
            z->warm = 1;
        }
        uint32_t count = 0, tail = 0;
        for (unsigned pass = 0; pass < z->t.passes; pass++) {
            run_pass(z, w, a, pool, base, lo, pos, n, ll, reps);
            count = trace(z, w, a, base + pos, n, ll, z->seq + total, &tail);
            update_prices(w);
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
