/* Tests of the CM block codec: round trips, block splits, reset, slide, scalar/SIMD equality, truncation,
   corruption, limits and the planner. Links the library build; a scalar copy is compiled in below. */
#define aer_cm_memory s_memory
#define aer_cm_size_code s_size_code
#define aer_cm_new s_new
#define aer_cm_free s_free
#define aer_cm_reset s_reset
#define aer_cm_slide s_slide
#define aer_cm_copy s_copy
#define aer_cm_threshold s_threshold
#define aer_cm_tally s_tally
#define aer_cm_probe s_probe
#define aer_cm_choose s_choose
#define aer_cm_model s_model
#define aer_cm_counts s_counts
#define aer_cm_cycles s_cycles
#define aer_cm_encode s_encode
#define aer_cm_decode s_decode
#define AER_CM_SCALAR
#include "entropy/cm.c"
#undef aer_cm_memory
#undef aer_cm_size_code
#undef aer_cm_new
#undef aer_cm_free
#undef aer_cm_reset
#undef aer_cm_slide
#undef aer_cm_copy
#undef aer_cm_threshold
#undef aer_cm_tally
#undef aer_cm_probe
#undef aer_cm_choose
#undef aer_cm_model
#undef aer_cm_counts
#undef aer_cm_cycles
#undef aer_cm_cycles
#undef aer_cm_encode
#undef aer_cm_decode
#undef AER_CM_H
#include "entropy/cm.h"
#include <stdio.h>
#include <stdlib.h>

static const aer_allocator heap;
static int checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static uint32_t seed = 12345;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }

enum { N = 60000 };
static uint8_t in[N + 64], out[N + 64], buf[2 * N], buf2[2 * N];
static const char *const word[8] = {"return ", "static ", "int x = 0;\n", "    if (", "2026-12-22 INFO ", "\"key\": ", "}\n", "\x1b[32mok\x1b[0m\n"};

static uint32_t make(int kind, uint32_t n)
{
    uint32_t i = 0;
    switch (kind) {
    case 0: for (; i < n; i++) in[i] = (uint8_t)rnd(); break;
    case 1: memset(in, 'a', n); break;
    case 2: memset(in, 0, n); break;
    case 3: while (i < n) for (const char *s = word[rnd() & 7]; *s && i < n; ) in[i++] = (uint8_t)*s++; break;
    case 4:                              /* long repeats with rare edits, reaches the deep path */
        for (; i < n; i++) in[i] = i < 3000 ? (uint8_t)(rnd() % 90 + 32) : in[i - 3000];
        for (int k = 0; k < 6 && n > 8000; k++) in[6000 + rnd() % (n - 6000)] ^= 1;
        break;
    default: for (; i < n; i++) in[i] = (uint8_t)(i * 7 >> (i & 3)); break;
    }
    return n;
}
/* Encodes in blocks of b bytes, checks that the scalar build emits the same bytes, decodes with both. */
static void trip(uint32_t n, unsigned cfg, uint32_t b, unsigned thr)
{
    aer_cm *e = aer_cm_new(&heap, cfg), *d = aer_cm_new(&heap, cfg), *se = s_new(&heap, cfg);
    CHECK(e && d && se);
    memset(out, 0xEE, sizeof out);
    for (uint32_t p = 0; p < n; p += b) {
        const uint32_t q = n - p < b ? n : p + b;
        aer_cm_threshold(e, thr); s_threshold(se, thr);
        const size_t k = aer_cm_encode(e, in, 0, p, q, buf, sizeof buf);
        CHECK(k >= 2 && k < (q - p) + (q - p) / 16 + 16);
        CHECK(s_encode(se, in, 0, p, q, buf2, sizeof buf2) == k && !memcmp(buf, buf2, k));
        CHECK(aer_cm_decode(d, buf, k, out, 0, p, q) == AER_OK);
        CHECK(!memcmp(in, out, q) && out[q] == 0xEE);
    }
    s_reset(se);
    memset(out, 0, sizeof out);
    aer_cm_reset(e); aer_cm_threshold(e, thr);
    if (n) {
        const size_t k = aer_cm_encode(e, in, 0, 0, n, buf, sizeof buf);
        CHECK(k && s_decode(se, buf, k, out, 0, 0, n) == AER_OK && !memcmp(in, out, n));
    }
    aer_cm_free(e); aer_cm_free(d); s_free(se);
}
static void damage(void)
{
    enum { M = 4000 };
    make(3, M);
    aer_cm *e = aer_cm_new(&heap, 0x10), *d = aer_cm_new(&heap, 0x10);
    const size_t k = aer_cm_encode(e, in, 0, 0, M, buf, sizeof buf);
    CHECK(k > 0);
    int rejected = 0;
    for (int i = 0; i < 48; i++) {
        /* exact-size heap copies so that a sanitizer sees any overrun */
        const size_t len = i < 20 ? (size_t)i * (k - 1) / 19 : k;                 /* 0 .. k-1, then full */
        uint8_t *src = malloc(len ? len : 1), *dst = malloc(M);
        memcpy(src, buf, len);
        if (i >= 20) src[i < 25 ? (size_t)i % 2 : 2 + rnd() % (k - 2)] ^= (uint8_t)(1 + rnd() % 255);
        if (i >= 42) for (size_t j = 2; j < k; j++) src[j] = (uint8_t)rnd();
        aer_cm_reset(d);
        memset(dst, 0, M);
        const aer_status st = aer_cm_decode(d, src, len, dst, 0, 0, M);
        CHECK(st == AER_OK || st == AER_E_CORRUPT);
        if (st == AER_OK) {              /* then it is the one valid payload of whatever came out */
            aer_cm_reset(e); aer_cm_threshold(e, src[1]);
            CHECK(aer_cm_encode(e, dst, 0, 0, M, buf2, sizeof buf2) == len && !memcmp(buf2, src, len));
            aer_cm_threshold(e, 242);
        }
        if (len < 2) CHECK(st == AER_E_CORRUPT);
        rejected += st != AER_OK;
        free(src); free(dst);
    }
    CHECK(rejected > 0);
    memcpy(buf2, buf, k); buf2[k] = 0;
    aer_cm_reset(d);
    CHECK(aer_cm_decode(d, buf2, k + 1, out, 0, 0, M) == AER_E_CORRUPT);       /* unused payload byte */
    /* every output limit: fits exactly or reports 0, never writes past cap */
    for (size_t cap = 0; cap <= k; cap += cap < 8 || cap + 8 > k ? 1 : k / 5) {
        memset(buf2, 0x5A, k + 8);
        aer_cm_reset(e);
        const size_t r = aer_cm_encode(e, in, 0, 0, M, buf2, cap);
        CHECK(r == (cap >= k ? k : 0) && buf2[cap] == 0x5A);
    }
    aer_cm_free(e); aer_cm_free(d);
}
/* A 16 KiB window over a buffer that is moved down after each block; the decoder slides at other times. */
static void sliding(void)
{
    enum { W = 16384, B = 4096 };
    make(4, N);
    static uint8_t eb[W + 2 * B], db[W + 6 * B];
    aer_cm *e = aer_cm_new(&heap, 0x02), *d = aer_cm_new(&heap, 0x02);
    uint32_t ep = 0, dp = 0;
    for (uint32_t p = 0; p + B <= N; p += B) {
        if (ep + B > sizeof eb) { const uint32_t s = ep - W; memmove(eb, eb + s, W); aer_cm_slide(e, s); ep = W; }
        if (dp + B > sizeof db) { const uint32_t s = dp - W; memmove(db, db + s, W); aer_cm_slide(d, s); dp = W; }
        if (p == 9 * B) { aer_cm_reset(e); aer_cm_reset(d); }
        const uint32_t since = p >= 9 * B ? p - 9 * B : p, h = since < W ? since : W;
        memcpy(eb + ep, in + p, B);
        const size_t k = aer_cm_encode(e, eb, ep - h, ep, ep + B, buf, sizeof buf);
        CHECK(k && aer_cm_decode(d, buf, k, db, dp - h, dp, dp + B) == AER_OK);
        CHECK(!memcmp(db + dp, in + p, B));
        ep += B; dp += B;
    }
    aer_cm_free(e); aer_cm_free(d);
}
/* Positions are 32-bit and wrap after 4 GiB. A huge slide brings the wrap near; encoder and decoder keep the
   block at different buffer offsets, as real ones do. */
static void wrapping(void)
{
  for (int kind = 0; kind < 2; kind++) {
    enum { B = 6000, OFF = 777 };
    static uint8_t eb[2 * B], db[2 * B + OFF];
    /* a run keeps one match alive across the wrap; edited repeats make its length matter to the output */
    for (int i = 0; i < 2 * B; i++)
        eb[i] = (uint8_t)(!kind ? 'a' : i % B < 700 ? rnd() : rnd() % 80 == 0 ? rnd() : eb[i - 700]);
    aer_cm *e = aer_cm_new(&heap, 0), *d = aer_cm_new(&heap, 0);
    for (int i = 0; i < 2; i++) {
        const uint32_t p = (uint32_t)i * B;
        const size_t k = aer_cm_encode(e, eb, 0, p, p + B, buf, sizeof buf);
        CHECK(k && aer_cm_decode(d, buf, k, db, OFF, OFF + p, OFF + p + B) == AER_OK);
        CHECK(!memcmp(db + OFF, eb, p + B));
        aer_cm_slide(e, 0u - B - 3000); aer_cm_slide(d, 0u - B - 3000);
    }
    aer_cm_free(e); aer_cm_free(d);
  }
}
static void planning(void)
{
    make(3, N);
    aer_cm *z = aer_cm_new(&heap, 2);
    unsigned m = 9, t = 999;
    aer_cm_tally y = {0};
    aer_cm_probe(z, in, 0, 0, N, &y);
    CHECK(aer_cm_choose(&y, UINT64_MAX, 0, &m, &t) && m == 3 && t == 250);
    CHECK(!aer_cm_choose(&y, 0, 0, &m, &t) && m == 0 && t == 0);
    CHECK(aer_cm_choose(&y, 700ull * N, 0, &m, &t) && m < 4 && t <= 250);
    m = 2;
    CHECK(aer_cm_choose(&y, UINT64_MAX, 1, &m, &t) && m == 2 && t == 250);
    CHECK(!aer_cm_choose(&y, 0, 1, &m, &t) && m == 2 && t == 0);
    /* the prediction is exact: the encoder mixes as many bytes as the probe said */
    uint64_t want = z ? 0 : 1, f, x, px = y.mixed;
    aer_cm *q = aer_cm_new(&heap, 2);
    CHECK(q != NULL);
    aer_cm_model(z, 1); aer_cm_threshold(z, 0);
    CHECK(aer_cm_encode(z, in, 0, 0, N, buf, sizeof buf));
    aer_cm_counts(z, &f, &x);
    CHECK(f + x == N && x == px && want == 0);              /* threshold 0 mixes only the misses */
    CHECK(!aer_cm_model(z, 4));
    /* a probe one block ahead stays exact over blocks, thresholds and a moving window */
    const uint32_t bl = N / 5, win = N / 3;
    aer_cm_reset(z); aer_cm_model(q, 1);
    unsigned pt;
    m = 1; want = 0;
    for (uint32_t s = 0, off = 0; s + bl <= N; s += bl) {
        uint32_t d = s > win ? s - win - off : 0, b = s - off - d;
        off += d;
        aer_cm_slide(z, d); aer_cm_slide(q, d);
        y = (aer_cm_tally){0};
        aer_cm_probe(z, in + off, b > win ? b - win : 0, b, b + bl, &y);
        CHECK(aer_cm_choose(&y, 500ull * bl, 1, &m, &t) || t == 0);
        aer_cm_threshold(q, t);
        CHECK(aer_cm_encode(q, in + off, b > win ? b - win : 0, b, b + bl, buf, sizeof buf));
        uint64_t cost = aer_cm_cycles(q) - want;
        want += cost;
        CHECK(aer_cm_choose(&y, cost, 1, &m, &pt) && pt >= t);   /* what the block took is what the plan said, to the cycle */
        CHECK(!aer_cm_choose(&y, cost - 1, 1, &m, &pt) || pt < t);
    }
    aer_cm_free(z); aer_cm_free(q);
    CHECK(!aer_cm_memory(12) && !aer_cm_memory(0x40) && aer_cm_memory(0x3b) && !aer_cm_new(&heap, 0xff));
    CHECK(aer_cm_memory(0x3a) <= (size_t)112 << 20);        /* with a 128 MiB window this stays under 256 MiB */
}
int main(void)
{
    static const uint32_t len[] = {1, 2, 3, 15, 16, 17, 255, 4097};
    for (int kind = 0; kind < 6; kind++) {
        trip(make(kind, len[kind]), (unsigned)(kind & 3) << 4, len[kind], 242);
        if (kind < 2) trip(make(3, len[kind + 6]), 0x30, len[kind + 6], 242);
        for (unsigned m = kind & 1; m < 4; m += 2) trip(make(kind, 20000), m << 4 | 1, 7001, m * 80);
    }
    trip(make(4, N), 0x20, 30011, 242);
    damage();
    sliding();
    wrapping();
    planning();
    printf("ok %d checks\n", checks);
    return 0;
}
