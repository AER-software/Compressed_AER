/* The optimal parser and the match finders against exhaustive search on short inputs. */
/* Included for their static functions; they replace the copies in libaer.a. */
#include "lz/encode.c"
#include "lz/opt.c"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static const aer_allocator heap;
static uint64_t seed = 88172645463325252u;
static uint32_t rnd(uint32_t n) {
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return (uint32_t)((seed >> 32) * n >> 32);
}

/* Fixed costs in bits: literal 7, run 3, length 4, recent distance 3, 4, 4, other distance 7, plus
   extra bits. Inputs have at most 15 bytes, so runs have no extra bits. */
static void fixed_prices(work *w) {
    for (unsigned s = 0; s < 256; s++) w->price.lit[s] = 7 * ONE;
    for (unsigned s = 0; s <= LZ_MAX_SYM; s++) {
        w->price.sym[0][s] = (3 + lz_bucket_bits(s)) * ONE;
        w->price.sym[1][s] = (4 + lz_bucket_bits(s)) * ONE;
        w->price.sym[2][s] = (s == 0 ? 3 : s < 3 ? 4 : 7 + lz_bucket_bits(s)) * ONE;
    }
}
static uint32_t seq_cost(const work *w, uint32_t ll, uint32_t ml, uint32_t ofv) {
    return w->price.sym[0][lz_bucket(ll)] + w->price.sym[1][lz_bucket(ml - LZ_MIN_MATCH)] +
           w->price.sym[2][lz_bucket(ofv)];
}
/* Cheapest cost below `limit` over all parses: every length, distance and offset value. */
static uint32_t oracle(const work *w, const uint8_t *s, uint32_t n, uint32_t i, uint32_t ll,
                       const uint32_t *reps, uint32_t limit) {
    if (i == n) return 0;
    uint32_t best = limit;
    if (best > 7 * ONE) {
        uint32_t c = 7 * ONE + oracle(w, s, n, i + 1, ll + 1, reps, best - 7 * ONE);
        if (c < best) best = c;
    }
    for (uint32_t v = 0; v < i + 3; v++) {
        uint32_t r[LZ_REPS] = {reps[0], reps[1], reps[2]}, d = lz_use_offset(r, v), len = 0;
        if (d > i) continue;
        while (i + len < n && s[i + len] == s[i + len - d]) len++;
        for (; len >= LZ_MIN_MATCH; len--) {
            uint32_t c = seq_cost(w, ll, len, v);
            if (c >= best) continue;
            c += oracle(w, s, n, i + len, 0, r, best - c);
            if (c < best) best = c;
        }
    }
    return best;
}

static void test_parse(void) {
    enum { CASES = 1500 };
    static const uint8_t arrivals[] = {1, 2, 4, 8};
    uint64_t total_best = 0, total[4] = {0};
    unsigned exact[4] = {0};
    aer_lz *z[4];
    for (int a = 0; a < 4; a++) {
        lz_tuning t = {.hash_log = 11, .chain_log = 11, .depth = 64, .nice = 64,
                       .arrivals = arrivals[a], .passes = 1};
        CHECK((z[a] = lz_new_tuned(&heap, &t, 10)) != NULL);
    }
    for (int c = 0; c < CASES; c++) {
        uint8_t s[15];
        uint32_t n = 4 + rnd(12), best = 0;
        for (uint32_t i = 0; i < n; i++) s[i] = (uint8_t)rnd(2 + (uint32_t)c % 3);
        for (int a = 0; a < 4; a++) {
            const unsigned k = arrivals[a];
            work *w = z[a]->opt;
            uint32_t tail, cost = 0, pos = 0;
            fixed_prices(w);
            if (a == 0) best = oracle(w, s, n, 0, 0, lz_first_reps, 7 * ONE * n + 1);
            aer_lz_reset(z[a]);
            search_region(z[a], s, 0, 0, n, n);
            run_pass(z[a], w, arrivals_of(z[a]), k, pool_of(z[a]), s, 0, 0, n, 0, lz_first_reps);
            uint32_t m = trace(w, arrivals_of(z[a]), k, s, n, 0, z[a]->seq, &tail);
            for (uint32_t i = 0; i < m; i++) {
                const lz_seq *q = &z[a]->seq[i];
                cost += 7 * ONE * q->ll + seq_cost(w, q->ll, q->ml, q->ofv);
                pos += q->ll + q->ml;
            }
            CHECK(pos + tail == n);
            cost += 7 * ONE * tail;
            CHECK(cost >= best);
            exact[a] += cost == best;
            total[a] += cost;
        }
        total_best += best;
    }
    for (int a = 0; a < 4; a++) {
        printf("parse, %u arrivals: %u of %u optimal, %.3f%% above the optimum\n", arrivals[a], exact[a],
               (unsigned)CASES, 100.0 * (double)(total[a] - total_best) / (double)total_best);
        aer_lz_free(z[a]);
    }
    CHECK(exact[3] >= exact[0] && exact[3] * 100 >= CASES * 99);
}

/* Share of positions where a finder reports the longest match, at its smallest distance. */
static void test_recall(void) {
    enum { N = 4000 };
    static const uint16_t depths[] = {4, 16, 64, 256};
    uint8_t s[N];
    for (uint32_t i = 0; i < N;) {
        if (i < 8 || rnd(4) == 0) { s[i++] = (uint8_t)('a' + rnd(6)); continue; }
        for (uint32_t d = 1 + rnd(i), len = 1 + rnd(9); len-- && i < N; i++) s[i] = s[i - d];
    }
    for (int t = 0; t < 4; t++) {
        /* The chain search returns the best estimated gain, which may prefer a shorter, nearer match. */
        lz_tuning u = {.hash_log = 13, .chain_log = 13, .depth = depths[t], .nice = 512};
        aer_lz *chain = lz_new_tuned(&heap, &u, 12);
        const uint32_t far[LZ_REPS] = {N, N, N};
        unsigned chain_length = 0;
        CHECK(chain);
        u.arrivals = u.passes = 1;
        aer_lz *z = lz_new_tuned(&heap, &u, 12);
        CHECK(z);
        search_region(z, s, 0, 0, N, N);
        const work *w = z->opt;
        const found *pool = pool_of(z);
        unsigned have = 0, length = 0, both = 0;
        for (uint32_t i = 0; i + 4 <= N; i++) {
            uint32_t best = 3, dist = 0;
            for (uint32_t d = 1; d <= i; d++) {
                uint32_t len = match_len(s + i - d, s + i, s + N);
                if (len > best) best = len, dist = d;
            }
            match h = search(chain, s, 0, i, N, far);
            CHECK(h.len <= (dist ? best : LZ_MIN_MATCH));
            if (!dist) continue;
            have++;
            chain_length += h.len == best;
            for (uint32_t m = w->first[i]; m < w->first[i + 1]; m++)
                CHECK(pool[m].dist <= i &&
                      match_len(s + i - pool[m].dist, s + i, s + N) >= pool[m].len);
            if (w->first[i] == w->first[i + 1]) continue;
            found last = pool[w->first[i + 1] - 1];
            length += last.len == best;
            both += last.len == best && last.dist == dist;
        }
        printf("tree, depth %u: longest match %.2f%%, also nearest %.2f%% of %u positions\n", depths[t],
               100.0 * length / have, 100.0 * both / have, have);
        printf("chain, depth %u: longest match %.2f%%\n", depths[t], 100.0 * chain_length / have);
        if (t == 3) CHECK(both == have);
        aer_lz_free(z);
        aer_lz_free(chain);
    }
}

/* Every cached match must be real. Regions end inside long near-repeats, which is where a tree
   ordered by bytes that are not known yet would go wrong. */
static void test_regions(void) {
    enum { N = 1 << 16, PHRASE = 700 };
    static const uint16_t nice[] = {128, 192, 512};
    uint8_t *s = malloc(N), phrase[PHRASE];
    CHECK(s);
    for (int c = 0; c < 60; c++) {
        for (int i = 0; i < PHRASE; i++) phrase[i] = (uint8_t)('a' + rnd(c % 2 ? 2 : 20));
        for (uint32_t i = 0; i < N;) {      /* copies of one phrase with a few changed bytes */
            uint32_t from = rnd(PHRASE / 2), len = 1 + rnd(PHRASE - from);
            for (uint32_t k = 0; k < len && i < N; k++)
                s[i++] = rnd(150) ? phrase[from + k] : (uint8_t)('a' + rnd(20));
        }
        lz_tuning t = {.hash_log = 14, .chain_log = 17, .depth = 128, .nice = nice[c % 3],
                       .arrivals = 1, .passes = 1};
        aer_lz *z = lz_new_tuned(&heap, &t, 16);
        CHECK(z);
        for (uint32_t pos = 0; pos < N;) {
            uint32_t n = 1 + rnd(c % 4 ? 3000 : 300);
            if (n > N - pos) n = N - pos;
            search_region(z, s, 0, pos, n, pos + n);
            const work *w = z->opt;
            const found *pool = pool_of(z);
            for (uint32_t i = 0; i < n; i++)
                for (uint32_t m = w->first[i]; m < w->first[i + 1]; m++) {
                    uint32_t p = pos + i, d = pool[m].dist, len = pool[m].len;
                    CHECK(d >= 1 && d <= p && len <= pos + n - p);
                    CHECK(!memcmp(s + p, s + p - d, len));
                }
            pos += n;
        }
        aer_lz_free(z);
    }
    free(s);
}

int main(void) {
    test_regions();
    test_parse();
    test_recall();
    puts("oracle: ok");
    return 0;
}
