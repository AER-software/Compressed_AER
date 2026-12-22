/* proofs/01-counting.md and 02-reversibility.md: varint, bucket code, canonical codes, overlap copy,
   and the size of a frame in the worst case. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { printf("FAIL line %d: %s\n", __LINE__, #e); exit(1); } } while (0)

static int put_varint(uint8_t *p, uint64_t v) {
    int n = 0;
    while (v >= 128) { p[n++] = (uint8_t)(v | 128); v >>= 7; }
    p[n++] = (uint8_t)v;
    return n;
}
/* Length, or 0 when invalid or incomplete. */
static int get_varint(const uint8_t *p, int n, uint64_t *v) {
    *v = 0;
    for (int i = 0; i < n && i < 10; i++) {
        if (i == 9 && p[i] > 1) return 0;
        *v |= (uint64_t)(p[i] & 127) << (7 * i);
        if (p[i] < 128) return p[i] || !i ? i + 1 : 0;
    }
    return 0;
}
static void varint_round(uint64_t v) {
    uint8_t b[10];
    uint64_t w;
    int n = put_varint(b, v);
    CHECK(get_varint(b, n, &w) == n && w == v);
    for (int k = 0; k < n; k++) CHECK(!get_varint(b, k, &w));
}
static void varints(void) {
    for (uint64_t v = 0; v < 1 << 20; v++) varint_round(v);
    for (int s = 0; s < 64; s++)
        for (int d = -2; d <= 2; d++) varint_round(((uint64_t)1 << s) + (uint64_t)d);
    /* Every string of 1..3 bytes that parses completely is the encoding of its value. */
    for (int n = 1; n <= 3; n++)
        for (uint32_t s = 0; s < 1u << (8 * n); s++) {
            uint8_t b[3] = {(uint8_t)s, (uint8_t)(s >> 8), (uint8_t)(s >> 16)}, e[10];
            uint64_t v;
            if (get_varint(b, n, &v) == n) CHECK(put_varint(e, v) == n && !memcmp(b, e, (size_t)n));
        }
}

static int flog2(uint32_t v) { int n = 0; while (v >>= 1) n++; return n; }
static uint32_t bucket(uint32_t v, int *k, uint32_t *extra) {
    if (v < 16) { *k = 0; *extra = 0; return v; }
    int n = flog2(v);
    *k = n - 2;
    *extra = v & ((1u << *k) - 1);
    return (uint32_t)(16 + 4 * (n - 4)) + ((v >> *k) & 3);
}
static uint32_t unbucket(uint32_t s, uint32_t extra) {
    if (s < 16) return s;
    int k = (int)(s - 16) / 4 + 2;
    return ((4 | (s & 3)) << k) + extra;
}
static uint32_t bucket_round(uint32_t v) {
    int k;
    uint32_t e, s = bucket(v, &k, &e);
    CHECK(unbucket(s, e) == v);
    return s;
}
static void buckets(void) {
    /* Bucket s covers [unbucket(s,0), unbucket(s,2^k-1)], and the buckets tile 0..2^31-1 in order. */
    uint32_t next = 0;
    for (uint32_t s = 0; s <= 123; s++) {
        int k = s < 16 ? 0 : (int)(s - 16) / 4 + 2;
        CHECK(unbucket(s, 0) == next);
        CHECK(bucket_round(next) == s);
        next = unbucket(s, (1u << k) - 1) + 1;
        CHECK(bucket_round(next - 1) == s);
    }
    CHECK(next == 1u << 31);
    for (uint32_t v = 0; v < 1 << 22; v++) bucket_round(v);
    CHECK(bucket_round((1u << 24) - 3) == 95);                /* longest run before a match */
    CHECK(bucket_round((1u << 30) + (1u << 24) - 1) == 120);  /* largest offset value */
}

/* Canonical codes: every complete length vector over up to 7 symbols with lengths <= 6. */
static long vectors;
static void code_round(const int *len, int n) {
    uint32_t code[8] = {0}, next = 0;
    for (int l = 1; l <= 6; l++, next <<= 1)
        for (int s = 0; s < n; s++) if (len[s] == l) code[s] = next++;
    /* Prefix-free and exhaustive: each 6-bit word starts with exactly one codeword. */
    for (uint32_t w = 0; w < 64; w++) {
        int hits = 0;
        for (int s = 0; s < n; s++) hits += len[s] && w >> (6 - len[s]) == code[s];
        CHECK(hits == 1);
    }
    vectors++;
}
static void codes(int *len, int n, int at, int kraft) {
    if (kraft > 64) return;
    if (at == n) { if (kraft == 64) code_round(len, n); return; }
    for (len[at] = 0; len[at] <= 6; len[at]++) codes(len, n, at + 1, kraft + (len[at] ? 64 >> len[at] : 0));
}

static void overlap(void) {
    int differs = 0;
    for (int d = 1; d <= 12; d++)
        for (int m = 1; m <= 40; m++) {
            uint8_t a[64], b[64];
            for (int i = 0; i < 64; i++) a[i] = b[i] = (uint8_t)(i * 37 + 1);
            for (int i = 0; i < m; i++) a[12 + i] = a[12 + i - d];
            for (int i = 0; i < m; i++) CHECK(a[12 + i] == b[12 - d + i % d]);   /* periodic extension */
            memmove(b + 12, b + 12 - d, (size_t)m);
            CHECK(!memcmp(a, b, 64) == (m <= d));                               /* block copy: only m <= d */
            differs += m > d;
        }
    CHECK(differs);
}

static uint64_t vlen(uint64_t v) { uint8_t b[10]; return (uint64_t)put_varint(b, v); }
static void expansion(void) {
    /* Block cost under the rule comp + v(comp) <= raw never exceeds the RAW cost, which is <= raw + 5. */
    for (uint64_t raw = 1; raw <= 1 << 24; raw = raw < 70000 ? raw + 1 : raw + 4099 < 1 << 24 ? raw + 4099 : raw + 1) {
        uint64_t rawcost = 1 + vlen(raw) + raw, comp = raw;
        while (comp && comp + vlen(comp) > raw) comp--;
        if (comp) CHECK(1 + vlen(raw) + vlen(comp) + comp <= rawcost);
        CHECK(rawcost <= raw + 5);
    }
    /* The weaker rule comp < raw breaks the bound by 3 bytes. */
    uint64_t raw = 1 << 24, comp = raw - 1;
    CHECK(1 + vlen(raw) + vlen(comp) + comp == raw + 8);
    /* n + 21 + 5K for K full blocks plus one spare, against the exact all-RAW size. */
    for (uint64_t b = 1; b <= 1 << 24; b *= 2)
        for (uint64_t k = 0; k <= 5; k++)
            for (uint64_t tail = 0; tail < b && tail < 3; tail++) {
                uint64_t n = k * b + tail, blocks = k + (tail > 0);
                uint64_t size = 4 + 1 + 1 + vlen(n) + 1 + k * (1 + vlen(b) + b) + (tail ? 1 + vlen(tail) + tail : 0)
                              + 2 + 4;
                CHECK(size <= n + 21 + 5 * (blocks + 1));
            }
}

int main(void) {
    int len[8];
    varints();
    buckets();
    for (int n = 1; n <= 7; n++) codes(len, n, 0, 0);
    overlap();
    expansion();
    printf("primitives: varint, 124 buckets, %ld complete codes, overlap, expansion ok\n", vectors);
    return 0;
}
