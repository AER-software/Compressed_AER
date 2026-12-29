/* LZA and BWT blocks (levels 10 and 12): the frame does not depend on the threads, any number of threads decodes it, damaged blocks are
   refused or harmless, memory limits hold. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aer.h"
#include "pack.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
enum { N = 3500001 };
static uint32_t seed = 7;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static uint8_t *x, *y, *z, *w;
static unsigned long checks;

/* 0: words, 1: records with noise, 2: long repeats, 3: parts of all, with zeros between, 4: sentences from a large vocabulary, some said before */
static void fill(int kind, size_t n) {
    static const char *const word[16] = {"the ", "of ", "and ", "a ", "in ", "is ", "it ", "you ", "that ", "he ", "was ", "for ", "on ", "are ", "with ", "as "};
    if (kind == 3) {
        for (int k = 0; k < 3; k++) { fill(k, n / 4); memmove(x + n - (size_t)(3 - k) * (n / 4), x, n / 4); }
        memset(x, 0, n / 4);
        return;
    }
    if (kind == 4) {
        for (size_t i = 0; i < n;) {
            if (i > 3000 && rnd() % 9 == 0) { size_t d = 1 + rnd() % (i < 60000 ? i : 60000), l = 20 + rnd() % 200; while (l-- && i < n) x[i] = x[i - d], i++; continue; }
            uint32_t v = (rnd() % 4000 * (rnd() % 1000)) / 1000, h = (v + 3) * 2654435761u;
            for (unsigned k = 3 + (h >> 28) % 9; k-- && i < n; h = h * 69069 + 1) x[i++] = (uint8_t)('a' + (h >> 24) % 26);
            if (i < n) x[i++] = (uint8_t)(rnd() % 14 ? ' ' : ",.\n;"[rnd() % 4]);
        }
        return;
    }
    for (size_t i = 0; i < n;) {
        if (kind == 0) for (const char *s = word[(rnd() >> 7 & rnd() >> 9) & 15]; *s && i < n; s++) x[i++] = (uint8_t)*s;
        else if (kind == 1) { x[i] = (uint8_t)(i % 12 < 4 ? i / 12 >> 8 * (i % 12) : i % 12 < 9 ? rnd() >> 13 : i % 12); i++; }
        else if (i > 5000 && rnd() % 4) { size_t d = 1 + rnd() % 5000, l = 1 + rnd() % 900; while (l-- && i < n) x[i] = x[i - d], i++; }
        else for (int k = 0; k < 9 && i < n; k++) x[i++] = (uint8_t)(rnd() >> 11);
    }
}

static unsigned types(size_t len) {             /* set of the block types in y */
    aer_frame_info f;
    aer_block_info b;
    unsigned set = 0;
    CHECK(!aer_read_frame_info(y, len, &f));
    for (size_t i = f.header_size;; i += b.header_size + b.payload_len) {
        CHECK(!aer_read_block_info(y + i, len - i, &b));
        set |= 1u << b.type;
        if (b.last) return set;
    }
}

/* 48 MiB in LZA blocks, then a full BWT block, in a window of 64 MiB: the work space of the first must give way to that of the second. */
static void mixed(void) {
    enum { REGION = 1 << 24, M = 4 * REGION };
    uint8_t *keep = x, *c = malloc(aer_compress_bound(M)), *o = malloc(M);
    size_t len, m;
    aer_params p;
    aer_limits l;
    x = malloc(M);
    CHECK(x && c && o);
    fill(0, REGION);
    memcpy(x + 3 * REGION, x, REGION);
    fill(2, 3 * REGION);
    aer_params_init(&p);
    p.level = 12;
    p.threads = 5;
    CHECK(!aer_encode(c, aer_compress_bound(M), &len, x, M, &p));
    uint8_t *t = y;
    y = c;
    CHECK((types(len) & 0x30) == 0x30);
    y = t;
    aer_limits_init(&l);
    int one = 1;
    for (size_t limit = l.max_memory; one; limit -= limit / 5)
        for (int n = 1; n <= 16; n += 5) {
            l.max_memory = limit;
            l.threads = n;
            aer_status s = aer_decode(o, M, &m, c, len, NULL, &l);
            CHECK(!s ? m == M && !memcmp(o, x, M) : s == AER_E_MEMORY_LIMIT);
            if (n == 1) one = !s;
            CHECK((s == AER_OK) == one);               /* more threads never need more than is there */
            checks++;
        }
    CHECK(l.max_memory < (size_t)256 << 20);
    free(o); free(c); free(x);
    x = keep;
}

static void *get(void *o, size_t k) { (void)o; return malloc(k); }
static void put(void *o, void *p) { (void)o; free(p); }
/* A run of LZA blocks that continues a frame, as at level 10 above 64 MiB: its first block has bytes before it that its encoder does not see. */
static void border(void) {
    static const aer_allocator heap = {get, put, NULL};
    enum { HEAD = 1 << 20, ALL = 3 << 20 };
    for (int kind = 0; kind < 4; kind++) {
        aer_frame_info f;
        aer_params p;
        aer_limits l;
        size_t len, m, at;
        uint8_t *a, *b;
        fill(kind == 3 ? 1 : kind, ALL);
        if (kind == 3) for (uint32_t i = 0, v = 0; i < ALL; i += 2) v += rnd() >> 28, x[i] = (uint8_t)v, x[i + 1] = (uint8_t)(v >> 8);   /* coded as differences */
        aer_params_init(&p);
        p.content_size = ALL;
        CHECK(!aer_encode(y, aer_compress_bound(N), &len, x, ALL, &p) && !aer_read_frame_info(y, len, &f));
        size_t na = aer_pack(&heap, 3, PACK_LZA, 1, 0, x, HEAD, &a), nb = aer_pack(&heap, 3, PACK_LZA, 0, 1, x + HEAD, ALL - HEAD, &b);
        CHECK(na && nb && na != SIZE_MAX && nb != SIZE_MAX);
        memcpy(z, y, at = f.header_size);
        memcpy(z + at, a, na);
        memcpy(z + (at += na), b, nb);
        memcpy(z + (at += nb), y + len - 4, 4);         /* the checksum of the same content */
        free(a); free(b);
        aer_limits_init(&l);
        CHECK(!aer_decode(w, ALL, &m, z, at + 4, NULL, &l) && m == ALL && !memcmp(w, x, ALL));
        checks++;
    }
}

int main(void) {
    static const size_t len[] = {4095, 4096, 70001, 1048577, N};
    size_t cap = aer_compress_bound(N), a, b, m;
    unsigned seen = 0;
    aer_limits l;
    x = malloc(N); y = malloc(cap); z = malloc(cap); w = malloc(N);
    CHECK(x && y && z && w);
    for (int kind = 0; kind < 5; kind++)
        for (int i = 0; i < 5; i++)
            for (int level = 10; level <= 12; level += 2) {
                size_t n = len[i];
                fill(kind, n);
                aer_params p;
                aer_params_init(&p);
                p.level = level;
                p.threads = 1;
                CHECK(!aer_encode(y, cap, &a, x, n, &p));
                p.threads = 5;
                CHECK(!aer_encode(z, cap, &b, x, n, &p) && a == b && !memcmp(y, z, a));
                seen |= types(a);
                if (kind == 4 && level == 12 && n > 70001) CHECK(types(a) & 0x40);
                for (int t = 0; t < 12; t += 3) {
                    aer_limits_init(&l);
                    l.threads = t;
                    memset(w, 1, n);
                    CHECK(!aer_decode(w, n, &m, y, a, NULL, &l) && m == n && !memcmp(w, x, n));
                    checks++;
                }
                /* less and less memory: the right content or a clean refusal */
                int refused = 0;
                for (l.max_memory = (size_t)200 << 20; l.max_memory > 1 << 16; l.max_memory = l.max_memory / 3 * 2) {
                    aer_status s = aer_decode(w, n, &m, y, a, NULL, &l);
                    CHECK(s == AER_E_MEMORY_LIMIT || (!refused && !s && m == n && !memcmp(w, x, n)));
                    refused |= s != AER_OK;
                }
                CHECK(refused || n < 5000);                /* tiny ones may be stored */
                if (n > 70001) continue;
                aer_limits_init(&l);
                l.threads = 3;
                for (int k = 0; k < 400; k++) {
                    memcpy(z, y, a);
                    for (unsigned j = 1 + rnd() % 3; j > 0; j--) z[7 + rnd() % (a - 7)] ^= (uint8_t)(1u << rnd() % 8);
                    aer_status s = aer_decode(w, n, &m, z, a, NULL, &l);
                    CHECK(s < 0 || (m == n && !memcmp(w, x, n)));       /* the checksum sees what the block does not */
                    checks++;
                }
                for (size_t k = 0; k < a; k += a / 97 + 1) CHECK(aer_decode(w, n, &m, y, k, NULL, &l) == AER_E_TRUNCATED);
            }
    CHECK((seen & 0x78) == 0x78);
    mixed();
    border();
    free(x); free(y); free(z); free(w);
    printf("parallel: %lu checks passed\n", checks);
    return 0;
}
