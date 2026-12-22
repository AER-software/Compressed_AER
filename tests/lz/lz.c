/* LZ block codec tests: src/lz against FORMAT.md sections 3-4. Exit 0 = pass. */
#include "lz/lz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static const aer_allocator heap;     /* malloc and free */
static uint64_t seed = 0x9e3779b97f4a7c15u;
static uint32_t rnd(uint32_t n) {
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return (uint32_t)((seed >> 32) * n >> 32);
}

/* Exact-size heap copies, so that ASan sees any access outside history, block or payload. */
static aer_status decode(const uint8_t *pay, size_t n, const uint8_t *hist, uint32_t nhist,
                         uint8_t *out, uint32_t raw) {
    uint8_t *p = malloc(n ? n : 1), *b = malloc((size_t)nhist + raw + !(nhist + raw));
    CHECK(p && b);
    if (n) memcpy(p, pay, n);
    if (nhist) memcpy(b, hist, nhist);
    aer_status st = aer_lz_decode(p, n, b, 0, nhist, nhist + raw);
    CHECK(!nhist || !memcmp(b, hist, nhist));
    if (out && raw) memcpy(out, b + nhist, raw);
    free(p);
    free(b);
    return st;
}

static size_t roundtrip(aer_lz *z, const uint8_t *src, uint32_t n) {
    uint8_t *in = malloc(n + !n), *pay = malloc(2 * (size_t)n + 64), *out = malloc(n + !n);
    CHECK(in && pay && out);
    memcpy(in, src, n);
    aer_lz_reset(z);
    size_t c = aer_lz_encode(z, in, 0, 0, n, pay, 2 * (size_t)n + 64);
    CHECK(c > 0 && !memcmp(in, src, n));
    CHECK(decode(pay, c, NULL, 0, out, n) == AER_OK && !memcmp(out, src, n));

    /* The exact size fits, one byte less does not, and state left by other inputs has no effect. */
    uint8_t *tight = malloc(c);
    CHECK(tight);
    aer_lz_reset(z);
    CHECK(aer_lz_encode(z, in, 0, 0, n, tight, c) == c && !memcmp(tight, pay, c));
    aer_lz_reset(z);
    CHECK(aer_lz_encode(z, in, 0, 0, n, tight, c - 1) == 0);
    free(tight);
    free(in);
    free(pay);
    free(out);
    return c;
}

/* Text-like data with short and long repeats. */
static void fill(uint8_t *p, uint32_t n, int kind) {
    for (uint32_t i = 0; i < n;) {
        if (kind == 0 || i < 8 || rnd(3) == 0) {
            p[i++] = (uint8_t)(kind == 0 ? rnd(256) : 'a' + rnd(kind == 1 ? 26 : 2));
            continue;
        }
        uint32_t d = 1 + rnd(rnd(4) ? (i < 64 ? i : 64) : i), len = 1 + rnd(rnd(20) ? 12 : 3000);
        while (len-- && i < n) p[i] = p[i - d], i++;
    }
}

static void test_exhaustive(void) {
    for (int level = 1; level <= 9; level += 4) {
        aer_lz *z = aer_lz_new(&heap, level, 10);
        CHECK(z);
        for (uint32_t k = 2; k <= 4; k++)
            for (uint32_t n = 1; n <= (k == 2 ? 11u : k == 3 ? 7u : 6u); n++) {
                uint32_t total = 1;
                uint8_t s[16];
                for (uint32_t i = 0; i < n; i++) total *= k;
                for (uint32_t v = 0; v < total; v++) {
                    for (uint32_t i = 0, x = v; i < n; i++, x /= k) s[i] = (uint8_t)(x % k);
                    roundtrip(z, s, n);
                }
            }
        aer_lz_free(z);
    }
}

static void test_random(void) {
    enum { N = 1 << 17 };
    uint8_t *p = malloc(N);
    CHECK(p);
    for (int level = 1; level <= 9; level++) {
        aer_lz *z = aer_lz_new(&heap, level, 17);
        CHECK(z);
        for (int t = 0; t < 40; t++) {
            uint32_t n = 1 + rnd(t < 30 ? 2000 : N);
            fill(p, n, t % 3);
            roundtrip(z, p, n);
        }
        memset(p, 7, N);
        CHECK(roundtrip(z, p, N) < 32);
        aer_lz_free(z);
    }
    free(p);
}

/* A tiny payload writer, independent of emit.c: literals in mode 0, symbols in mode 0. */
static size_t craft(uint8_t *o, const char *lit, const lz_seq *q, unsigned n) {
    size_t p = 0, nl = strlen(lit);
    uint64_t bits = 0;
    unsigned have = 0;
    o[p++] = (uint8_t)n;
    o[p++] = (uint8_t)nl;
    if (nl) o[p++] = 0;
    for (size_t i = 0; i < nl; i++) o[p++] = (uint8_t)lit[i];
    for (int k = 0; k < 3; k++) {
        if (n) o[p++] = 0;
        for (unsigned i = 0; i < n; i++)
            o[p++] = (uint8_t)lz_bucket(k == 0 ? q[i].ll : k == 1 ? q[i].ml - 3 : q[i].ofv);
    }
    for (unsigned i = 0; i < n; i++)
        for (int k = 0; k < 3; k++) {
            uint32_t v = k == 0 ? q[i].ll : k == 1 ? q[i].ml - 3 : q[i].ofv;
            unsigned b = lz_bucket_bits(lz_bucket(v));
            for (unsigned j = 0; j < b; j++) {
                bits |= (uint64_t)((v >> j) & 1) << have;
                if (++have == 8) o[p++] = (uint8_t)bits, bits = 0, have = 0;
            }
        }
    if (have) o[p++] = (uint8_t)bits;
    return p;
}

static void test_overlap(void) {
    uint8_t pay[256], out[4096];
    static const uint32_t lens[] = {3, 4, 15, 16, 17, 18, 19, 31, 63, 100, 1000, 4000};
    for (uint32_t d = 1; d <= 20; d++)
        for (size_t l = 0; l < sizeof lens / sizeof *lens; l++) {
            const char *lit = "abcdefghijklmnopqrstuvwxyz";
            for (uint32_t tail = 0; tail <= 6; tail += 6) {
                char text[32];
                memcpy(text, lit, 20 + tail);
                text[20 + tail] = 0;
                lz_seq q = {20, lens[l], d == 1 ? 0 : d + 2};
                uint32_t raw = 20 + lens[l] + tail;
                CHECK(decode(pay, craft(pay, text, &q, 1), NULL, 0, out, raw) == AER_OK);
                for (uint32_t i = 0; i < raw; i++) {
                    uint8_t want = i < 20 ? (uint8_t)lit[i]
                                 : i < 20 + lens[l] ? (uint8_t)lit[20 - d + (i - 20) % d]
                                 : (uint8_t)lit[i - lens[l]];
                    CHECK(out[i] == want);
                }
            }
        }
    /* All recent-distance rules: 1,4,8 -> R1=4 -> 4,1,8; R2=8 -> 8,4,1; R0; new 5 -> 5,8,4; R2=4. */
    lz_seq r[] = {{8, 3, 1}, {0, 3, 2}, {0, 3, 0}, {0, 3, 7}, {0, 3, 2}};
    uint32_t dist[] = {4, 8, 8, 5, 4};
    uint8_t want[23] = "abcdefgh";
    for (int i = 0; i < 15; i++) want[8 + i] = want[8 + i - dist[i / 3]];
    CHECK(decode(pay, craft(pay, "abcdefgh", r, 5), NULL, 0, out, 23) == AER_OK);
    CHECK(!memcmp(out, want, 23));
}

static void test_invalid(void) {
    uint8_t p[256], out[64];
    const uint8_t hist[5] = "wxyz";
    lz_seq q = {3, 5, 3 + 2};
    size_t n = craft(p, "abc", &q, 1);
    CHECK(decode(p, n, NULL, 0, out, 8) == AER_OK && !memcmp(out, "abcabcab", 8));
    CHECK(decode(p, n, NULL, 0, out, 7) != AER_OK);
    CHECK(decode(p, n, NULL, 0, out, 9) != AER_OK);
    q.ofv = 4 + 2;                                  /* one before the first byte */
    n = craft(p, "abc", &q, 1);
    CHECK(decode(p, n, NULL, 0, out, 8) == AER_E_CORRUPT);
    CHECK(decode(p, n, hist, 1, out, 8) == AER_OK && !memcmp(out, "abcwabcw", 8));
    q.ofv = 1;                                      /* R1 = 4 is just as far */
    CHECK(decode(p, craft(p, "abc", &q, 1), NULL, 0, out, 8) == AER_E_CORRUPT);
    q = (lz_seq){0, 3, 0};
    CHECK(decode(p, craft(p, "", &q, 1), NULL, 0, out, 3) == AER_E_CORRUPT);
    CHECK(decode(p, craft(p, "", &q, 1), hist, 4, out, 3) == AER_OK && !memcmp(out, "zzz", 3));
    q.ofv = 0x7fffffff;
    CHECK(decode(p, craft(p, "", &q, 1), hist, 4, out, 3) == AER_E_CORRUPT);
    /* The limit is lo, not the start of the buffer. */
    uint8_t b[8] = "wxyz";
    q.ofv = 3 + 2;
    n = craft(p, "", &q, 1);
    CHECK(aer_lz_decode(p, n, b, 2, 4, 7) == AER_E_CORRUPT);
    CHECK(aer_lz_decode(p, n, b, 1, 4, 7) == AER_OK && !memcmp(b, "wxyzxyz", 7));

    /* {payload, size, raw_len, valid}; literals only unless noted. */
    static const struct { uint8_t b[24]; size_t n; uint32_t raw; int ok; } v[] = {
        {{0, 2, 0, 'a', 'b'}, 5, 2, 1},
        {{0, 2, 0, 'a', 'b', 0}, 6, 2, 0},              /* trailing byte */
        {{0, 0x82, 0, 0, 'a', 'b'}, 6, 2, 0},           /* non-minimal varint */
        {{0, 2, 3, 'a', 'b'}, 5, 2, 0},                 /* unknown mode */
        {{0, 9, 1, 'x'}, 4, 9, 1},
        {{0, 4, 2, 1, 0x11, 1, 0x0a}, 7, 4, 1},         /* mode 2: codes 0 and 1 */
        {{0, 4, 2, 1, 0x11, 1, 0x1a}, 7, 4, 0},         /* nonzero padding */
        {{0, 4, 2, 1, 0x11, 2, 0x0a, 0}, 8, 4, 0},      /* one byte too many */
        {{0, 4, 2, 1, 0x11, 0}, 6, 4, 0},               /* no code bytes */
        {{0, 9, 2, 1, 0x11, 1, 0x0a}, 7, 9, 0},         /* one byte too few */
        {{0, 4, 2, 0, 0x01, 1, 0}, 7, 4, 0},            /* a single symbol is incomplete */
        {{0, 4, 2, 1, 0x21, 1, 0}, 7, 4, 0},            /* incomplete */
        {{0, 4, 2, 2, 0x11, 0x01, 1, 0}, 8, 4, 0},      /* oversubscribed */
        {{0, 4, 2, 2, 0x11, 0x00, 1, 0}, 8, 4, 0},      /* last length is zero */
        {{0, 4, 2, 2, 0x11, 0x10, 1, 0}, 8, 4, 0},      /* nonzero padding nibble */
        {{0, 4, 2, 3, 0x0d, 0x11, 1, 0}, 8, 4, 0},      /* repeat run past maxsym */
        {{0, 4, 2, 4, 0x0d, 0x11, 1, 0}, 8, 4, 0},      /* repeat as the first nibble */
        {{0, 4, 2, 4, 0x0e, 0x11, 1, 0x0a}, 8, 4, 1},   /* zero run, then symbols 3 and 4 */
        {{0, 4, 2, 7, 0xd3, 0x04, 2, 0, 0}, 9, 4, 1},   /* repeat run: eight codes of 3 bits */
        {{1, 0, 1, 124, 1, 0, 1, 0}, 8, 3, 0},          /* LL symbol out of range */
    };
    for (size_t i = 0; i < sizeof v / sizeof *v; i++) {
        aer_status st = decode(v[i].b, v[i].n, NULL, 0, out, v[i].raw);
        if ((st == AER_OK) != v[i].ok) { fprintf(stderr, "vector %zu: %d\n", i, st); exit(1); }
    }
}

/* Streams of blocks through one sliding buffer, as the frame layer does it. */
static void test_history(int level, uint32_t jump) {
    enum { W = 1 << 12, BLK = 1000, CAP = 3 * W, BLOCKS = 60 };
    aer_lz *z = aer_lz_new(&heap, level, 12), *fresh = aer_lz_new(&heap, level, 12);
    uint8_t *e = malloc(CAP), *d = malloc(CAP), pay[2 * BLK];
    CHECK(z && fresh && e && d);
    if (jump) {     /* brings the position bias close to its limit, so it wraps in mid-stream */
        aer_lz_slide(z, jump);
        aer_lz_reset(z);
    }
    uint32_t pos = 0, origin = 0;
    size_t bytes = 0, plain = 0;
    for (int b = 0; b < BLOCKS; b++) {
        if (pos + BLK > CAP) {
            uint32_t k = pos - W;
            memmove(e, e + k, W);
            memmove(d, d + k, W);
            pos -= k;
            origin = origin > k ? origin - k : 0;
            aer_lz_slide(z, k);
        }
        if (b % 23 == 22) { aer_lz_reset(z); origin = pos; }
        uint32_t lo = pos - origin > W ? pos - W : origin, end = pos + BLK;
        if (b > 2 && b % 3) memcpy(e + pos, e + pos - 2 * BLK - b, BLK);
        else fill(e + pos, BLK, 1);
        if (b % 7 == 5) {       /* the frame layer chose RUN and skipped the encoder */
            memset(e + pos, 'r', BLK);
            memset(d + pos, 'r', BLK);
        } else {
            size_t n = aer_lz_encode(z, e, lo, pos, end, pay, sizeof pay);
            CHECK(n && aer_lz_decode(pay, n, d, lo, pos, end) == AER_OK);
            CHECK(!memcmp(d + lo, e + lo, end - lo));
            bytes += n;
            aer_lz_reset(fresh);
            plain += aer_lz_encode(fresh, e, pos, pos, end, pay, sizeof pay);
        }
        pos = end;
    }
    CHECK(bytes * 4 < plain * 3);     /* history is really used */
    aer_lz_free(z);
    aer_lz_free(fresh);
    free(e);
    free(d);
}

static void test_damage(void) {
    enum { N = 3000 };
    uint8_t src[N], pay[2 * N];
    unsigned accepted = 0;
    aer_lz *z = aer_lz_new(&heap, 5, 12);
    CHECK(z);
    for (int kind = 1; kind <= 2; kind++)
        for (uint32_t raw = 40; raw <= N; raw = raw * 4 + 100) {
            fill(src, raw, kind);
            aer_lz_reset(z);
            size_t n = aer_lz_encode(z, src, 0, 0, raw, pay, sizeof pay);
            CHECK(n);
            for (size_t k = 0; k < n; k++) CHECK(decode(pay, k, NULL, 0, NULL, raw) != AER_OK);
            for (size_t k = 0; k < n; k++)
                for (int t = 0; t < 12; t++) {
                    uint8_t old = pay[k];
                    pay[k] = t < 8 ? (uint8_t)(old ^ 1 << t) : (uint8_t)rnd(256);
                    accepted += decode(pay, n, NULL, 0, NULL, raw) == AER_OK;
                    pay[k] = old;
                }
        }
    for (int t = 0; t < 200000; t++) {      /* structured garbage */
        size_t n = 1 + rnd(40);
        for (size_t k = 0; k < n; k++) pay[k] = (uint8_t)(rnd(3) ? rnd(5) : rnd(256));
        accepted += decode(pay, n, src, rnd(20), NULL, 1 + rnd(60)) == AER_OK;
    }
    CHECK(accepted > 0);
    aer_lz_free(z);
}

/* Optimal lengths against exhaustive search over all complete codes of n symbols. */
static uint64_t best_code(const uint32_t *w, unsigned n, unsigned left, unsigned min_len) {
    /* w ascending is matched with descending lengths, so assign w[n-1] first with short codes. */
    if (n == 0) return left == 0 ? 0 : UINT64_MAX;
    uint64_t best = UINT64_MAX;
    for (unsigned l = min_len; l <= LZ_MAX_CODE; l++) {
        unsigned use = 1u << (LZ_MAX_CODE - l);
        if (use > left) continue;
        if ((uint64_t)use * n < left) break;
        uint64_t r = best_code(w, n - 1, left - use, l);
        if (r != UINT64_MAX && r + (uint64_t)w[n - 1] * l < best) best = r + (uint64_t)w[n - 1] * l;
    }
    return best;
}
static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}
static void test_code_lengths(void) {
    for (int t = 0; t < 600; t++) {
        uint32_t w[256], n = t < 300 ? 2 + rnd(7) : 2 + rnd(255), kraft = 0;
        uint8_t len[256];
        uint64_t cost = 0;
        if (t % 50 == 49) n = 15;       /* Fibonacci weights force the length limit */
        for (uint32_t i = 0; i < n; i++)
            w[i] = t % 50 == 49 ? (i < 2 ? 1 : w[i - 1] + w[i - 2]) : 1 + rnd(1u << rnd(20));
        lz_code_lengths(w, n, len);
        for (uint32_t i = 0; i < n; i++) {
            CHECK(len[i] >= 1 && len[i] <= LZ_MAX_CODE);
            kraft += 1u << (LZ_MAX_CODE - len[i]);
            cost += (uint64_t)w[i] * len[i];
        }
        CHECK(kraft == 1u << LZ_MAX_CODE);
        if (n <= 15) {
            qsort(w, n, sizeof *w, cmp_u32);
            CHECK(cost == best_code(w, n, 1u << LZ_MAX_CODE, 1));
        }
    }
}

/* Fixed costs in bits: literal 8, sequence 12 + extra bits. The oracle tries every parse with every
   distance and carries the full recent-distance state. */
static uint32_t seq_cost(uint32_t ll, uint32_t ml, uint32_t ofv) {
    return 12 + lz_bucket_bits(lz_bucket(ll)) + lz_bucket_bits(lz_bucket(ml - 3)) +
           (ofv < 3 ? 0 : 2 + lz_bucket_bits(lz_bucket(ofv)));
}
static uint32_t oracle(const uint8_t *s, uint32_t n, uint32_t i, uint32_t ll, const uint32_t *reps,
                       uint32_t budget) {
    if (i == n) return 0;
    uint32_t best = budget;
    if (best > 8) {
        uint32_t c = 8 + oracle(s, n, i + 1, ll + 1, reps, best - 8);
        if (c < best) best = c;
    }
    for (uint32_t v = 0; v < i + 3; v++) {
        uint32_t r[3] = {reps[0], reps[1], reps[2]}, d = lz_use_offset(r, v), len = 0;
        if (d > i) continue;
        while (i + len < n && s[i + len] == s[i + len - d]) len++;
        for (; len >= 3; len--) {
            uint32_t c = seq_cost(ll, len, v);
            if (c >= best) continue;
            c += oracle(s, n, i + len, 0, r, best - c);
            if (c < best) best = c;
        }
    }
    return best;
}
static void test_oracle(void) {
    uint32_t total = 0, exact = 0, best_sum = 0, ours_sum = 0;
    aer_lz *z = aer_lz_new(&heap, 9, 10);
    CHECK(z);
    for (int t = 0; t < 300; t++) {
        uint8_t s[20];
        uint32_t n = 4 + rnd(15), ours = 0, pos = 0;
        for (uint32_t i = 0; i < n; i++) s[i] = (uint8_t)rnd(2 + t % 3);
        const lz_seq *q;
        aer_lz_reset(z);
        uint32_t m = lz_parse(z, s, 0, 0, n, &q);
        for (uint32_t i = 0; i < m; i++) {
            ours += 8 * q[i].ll + seq_cost(q[i].ll, q[i].ml, q[i].ofv);
            pos += q[i].ll + q[i].ml;
        }
        ours += 8 * (n - pos);
        uint32_t best = oracle(s, n, 0, 0, lz_first_reps, 8 * n + 1);
        CHECK(best <= ours && best <= 8 * n);
        total++;
        exact += best == ours;
        best_sum += best;
        ours_sum += ours;
    }
    printf("tiny parses: %u of %u optimal under fixed costs, %u vs %u bits\n", exact, total,
           ours_sum, best_sum);
    aer_lz_free(z);
}

int main(void) {
    test_code_lengths();
    test_overlap();
    test_invalid();
    test_exhaustive();
    test_random();
    for (int level = 1; level <= 9; level++) {
        test_history(level, 0);
        test_history(level, (1u << 31) - 20000);
    }
    test_damage();
    test_oracle();
    puts("lz: ok");
    return 0;
}
