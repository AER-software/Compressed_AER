/* S1 tests. usage: test_rice vectors/rice.txt [part]   part: 0 exhaustive, 1 random/extreme, 2 corruption
   test_rice --emit prints fresh vector lines. */
#include "rice.h"
#include <stdio.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static uint32_t S = 2463534242u;
static uint32_t rnd(void) { S ^= S << 13; S ^= S >> 17; S ^= S << 5; return S; }
static uint64_t checks;

/* Independent size oracle: whole-stream bits by the L(k) formula with no early exit. */
static uint64_t oracle_bits(const uint16_t *x, size_t n, const RiceCfg *c) {
    size_t J = (size_t)8 << c->jidx; uint64_t total = 0, run = 0;
    int32_t max = (int32_t)((1u << c->bits) - 1);
    for (size_t i = 0; i < n; i += J) {
        size_t m = n - i < J ? n - i : J; uint64_t best = m * c->bits; int zero = 1;
        for (unsigned k = 0; k <= (c->bits < 13 ? c->bits : 13); k++) {
            uint64_t s = 0;
            for (size_t j = i; j < i + m; j++) {
                uint32_t u = map_res(x[j], predict(x, j, c->pred, c->stride, c->row, max), c->bits, c->map);
                s += u / (1u << k) + 1 + k; if (u) zero = 0;
            }
            if (s < best) best = s;
        }
        if (zero) { run++; continue; }
        if (run) { total += 4 + 2 * ilog2_u64(run) + 1; run = 0; }
        total += 4 + best;
    }
    if (run) total += 4 + 2 * ilog2_u64(run) + 1;
    return total;
}
/* Exact-size heap copies so ASan sees any over-read or over-write. */
static size_t trip(const uint16_t *x, size_t n, const RiceCfg *c, uint8_t *keep) {
    size_t cap = rice_bound(n, c->bits, c->jidx);
    uint8_t *b = malloc(cap); CHECK(b);
    size_t z = rice_encode(x, n, c, b, cap, NULL); CHECK(z && z <= cap);
    uint8_t *f = malloc(z); uint16_t *y = malloc(n * 2 + 1); CHECK(f && y);
    memcpy(f, b, z);
    CHECK(rice_decode(f, z, y, n) == 0 && !memcmp(x, y, n * 2));
    RiceCfg d; uint64_t cnt; size_t h = rice_header(f, z, &d, &cnt);
    CHECK(h && cnt == n && z == h + (oracle_bits(x, n, c) + 7) / 8);
    if (keep) memcpy(keep, b, z);
    free(b); free(f); free(y); checks++;
    return z;
}
static void exhaustive(void) {
    /* every string of length 0..5 over all 3-bit samples, every predictor, map and J */
    for (size_t n = 0; n <= 5; n++) for (uint32_t v = 0; v < 1u << (3 * n); v++) {
        uint16_t x[5]; for (size_t j = 0; j < n; j++) x[j] = v >> (3 * j) & 7;
        for (unsigned p = 0; p < P_COUNT; p++) for (unsigned m = 0; m < M_COUNT; m++) {
            RiceCfg c = {3, p, m, v & 3, 1, n > 1 ? 2 : 1}; trip(x, n, &c, NULL);
        }
    }
    /* every string of length 0..12 over 1-bit samples */
    for (size_t n = 0; n <= 12; n++) for (uint32_t v = 0; v < 1u << n; v++) {
        uint16_t x[12]; for (size_t j = 0; j < n; j++) x[j] = v >> j & 1;
        RiceCfg c = {1, v % P_COUNT, v % M_COUNT, 0, 1, n > 2 ? 3 : 1}; trip(x, n, &c, NULL);
    }
    /* maps are bijections on every (prediction, sample) pair, bits 1..8 */
    for (unsigned b = 1; b <= 8; b++) for (unsigned m = 0; m < M_COUNT; m++) for (int p = 0; p < 1 << b; p++) {
        uint8_t seen[1024] = {0};
        for (int x = 0; x < 1 << b; x++) {
            uint32_t u = map_res(x, p, b, m);
            CHECK(u <= map_max(b, m) && !seen[u]++ && unmap_res(u, p, b, m) == x); checks++;
        }
    }
    /* length formula against bits really written, and early exit never changes the choice */
    for (uint32_t v = 0; v < 1u << 16; v++) {
        uint32_t u[4] = {v & 15, v >> 4 & 15, v >> 8 & 15, v >> 12};
        for (unsigned k = 0; k < 5; k++) {
            uint8_t b[16]; BitW w = {.p = b, .cap = 16};
            for (int j = 0; j < 4; j++) { bw_unary(&w, u[j] >> k); bw_put(&w, u[j], k); }
            uint64_t bits = w.n * 8 + w.fill, L = rice_len(u, 4, k, UINT64_MAX);
            CHECK(L == bits);
            for (uint64_t s = 1; s < 70; s += 13) CHECK(rice_len(u, 4, k, s) == (L < s ? L : s));
            checks++;
        }
    }
}
static void random_and_extremes(void) {
    static const unsigned depth[] = {8, 10, 12, 16};
    static const size_t len[] = {0, 1, 7, 8, 9, 15, 16, 17, 31, 63, 64, 65, 127, 128, 129, 1000, 4097};
    static uint16_t x[4097];
    for (unsigned d = 0; d < 4; d++) for (unsigned shape = 0; shape < 10; shape++) for (unsigned l = 0; l < 17; l++) {
        size_t n = len[l]; unsigned b = depth[d]; uint32_t max = (1u << b) - 1;
        for (size_t i = 0; i < n; i++) switch (shape) {
            case 0: x[i] = 0; break;                                   /* constant zero */
            case 1: x[i] = (uint16_t)max; break;                       /* constant max */
            case 2: x[i] = i & 1 ? (uint16_t)max : 0; break;           /* alternating extremes */
            case 3: x[i] = (uint16_t)(i & max); break;                 /* ramp */
            case 4: x[i] = (uint16_t)(rnd() & max); break;             /* incompressible */
            case 5: x[i] = (uint16_t)(max / 2 + rnd() % 9); break;     /* sensor noise */
            case 6: x[i] = rnd() % 97 ? 20 : (uint16_t)max; break;     /* hot pixels */
            case 7: x[i] = i < n / 2 ? 3 : (uint16_t)(max - 3); break; /* abrupt change */
            case 8: x[i] = rnd() % 200 ? 0 : 1; break;                 /* sparse */
            default: x[i] = (uint16_t)((i % 3) * (max / 3) + rnd() % 4); /* three channels */
        }
        for (unsigned p = 0; p < P_COUNT; p++) for (unsigned m = 0; m < M_COUNT; m++) for (unsigned j = 0; j < 4; j++) {
            size_t st = p == P_CHAN && n > 3 ? 3 : 1, row = n > 10 ? 1 + n / 7 : 1;
            RiceCfg c = {b, p, m, j, st, row}; trip(x, n, &c, NULL);
        }
    }
    uint16_t bad[2] = {0, 256}; uint8_t out[64]; RiceCfg c = {8, 0, 0, 0, 1, 1};
    CHECK(!rice_encode(bad, 2, &c, out, 64, NULL)); /* sample outside its declared depth */
}
static void corruption(void) {
    static uint16_t x[400], y[400]; uint8_t f[2000]; uint64_t rejected = 0, accepted = 0;
    for (unsigned i = 0; i < 400; i++) x[i] = i < 200 ? (uint16_t)(100 + rnd() % 20) : 100;
    for (unsigned p = 0; p < P_COUNT; p++) for (unsigned m = 0; m < M_COUNT; m++) {
        RiceCfg c = {8, p, m, 1, 1, 20}; size_t z = trip(x, 400, &c, f);
        for (size_t t = 0; t < z; t++) { /* every truncation is refused */
            uint8_t *g = malloc(t + 1); CHECK(g); memcpy(g, f, t);
            CHECK(rice_decode(g, t, y, 400)); free(g); checks++;
        }
        f[z] = 0; CHECK(rice_decode(f, z + 1, y, 400)); /* trailing byte */
        CHECK(rice_decode(f, z, y, 399));               /* caller's output limit */
        for (size_t b = 0; b < z * 8; b++) {            /* every single-bit flip is memory safe */
            uint8_t *g = malloc(z); CHECK(g); memcpy(g, f, z); g[b / 8] ^= (uint8_t)(128 >> b % 8);
            if (rice_decode(g, z, y, 400)) rejected++; else accepted++;
            free(g); checks++;
        }
    }
    /* quotient limit: k=0 block of 8-bit zigzag, unary one longer than any legal code */
    for (unsigned q = 510; q <= 513; q++) {
        uint8_t g[128] = {'R', 8, P_ZERO << 4 | M_ZIGZAG << 2, 1, 1, 0}; BitW w = {.p = g, .cap = 128, .n = 6};
        bw_put(&w, 0, 4); bw_unary(&w, q); bw_flush(&w);
        int r = rice_decode(g, w.n, y, 1);
        CHECK((r == 0) == (q == 510)); /* 510 = 2*255 is sample 255; 511 is sample -256; 512+ over limit */
        checks++;
    }
    { uint8_t g[256] = {'R', 8, 0, 1, 1, 0}; CHECK(rice_decode(g, 256, y, 1)); } /* endless zeros */
    { uint8_t g[] = {'R', 8, 0, 255, 255, 255, 255, 255, 255, 127, 1, 0}; RiceCfg c; uint64_t n; /* huge count */
      rice_header(g, sizeof g, &c, &n); CHECK(rice_decode(g, sizeof g, y, 400)); }
    for (unsigned t = 0; t < 200000; t++) { /* random garbage behind a plausible header */
        uint8_t g[40]; for (unsigned i = 0; i < 40; i++) g[i] = (uint8_t)rnd();
        g[0] = 'R'; g[1] = 1 + g[1] % 16; g[3] &= 127; g[4] = 1; g[5] = g[5] % 20;
        (void)rice_decode(g, rnd() % 41, y, 400); checks++;
    }
    printf("bit flips: %llu rejected, %llu decoded to other samples (no checksum in this format)\n",
           (unsigned long long)rejected, (unsigned long long)accepted);
}
/* vector line: name bits pred map jidx stride row samples(hex4,'-' if none) stream(hex) */
static size_t unhex(const char *s, unsigned w, uint16_t *o, size_t cap) {
    size_t n = 0; if (*s == '-') return 0;
    for (; *s; s += w) { unsigned v; char t[5] = {0}; memcpy(t, s, w); CHECK(n < cap && sscanf(t, "%x", &v) == 1); o[n++] = (uint16_t)v; }
    return n;
}
static void vectors(const char *path) {
    FILE *f = fopen(path, "r"); CHECK(f); char line[8192]; unsigned cnt = 0;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        char name[64], a[4096], b[4096]; RiceCfg c; uint16_t x[1000], z[2000]; uint8_t e[2000], g[2000];
        CHECK(sscanf(line, "%63s %u %u %u %u %zu %zu %4095s %4095s", name, &c.bits, &c.pred, &c.map, &c.jidx, &c.stride, &c.row, a, b) == 9);
        size_t n = unhex(a, 4, x, 1000), m = unhex(b, 2, z, 2000);
        for (size_t i = 0; i < m; i++) g[i] = (uint8_t)z[i];
        uint16_t y[1000];
        CHECK(rice_encode(x, n, &c, e, sizeof e, NULL) == m && !memcmp(e, g, m));
        CHECK(!rice_decode(g, m, y, n) && !memcmp(x, y, 2 * n)); cnt++;
    }
    fclose(f); CHECK(cnt >= 10); printf("%u vectors byte-exact both ways\n", cnt);
}
static void emit(void) {
    static const unsigned d[] = {8, 10, 12, 16}; char const *nm[] = {"ramp", "noise", "extremes", "zerorun"};
    for (unsigned s = 0; s < 4; s++) for (unsigned i = 0; i < 4; i++) {
        uint16_t x[40]; uint8_t o[400]; unsigned max = (1u << d[i]) - 1, n = s == 3 ? 40 : 19;
        for (unsigned j = 0; j < n; j++) x[j] = (uint16_t)(s == 0 ? j * 3 : s == 1 ? max / 2 + rnd() % 13 : s == 2 ? (j & 1) * max : j == 20);
        RiceCfg c = {d[i], s == 0 ? P_LIN2 : s == 1 ? P_MED : P_PREV, i % 3, s % 3, 1, s == 1 ? 5 : 0};
        size_t z = rice_encode(x, n, &c, o, sizeof o, NULL);
        printf("%s%u %u %u %u %u %zu %zu ", nm[s], d[i], c.bits, c.pred, c.map, c.jidx, c.stride, c.row);
        for (unsigned j = 0; j < n; j++) printf("%04x", x[j]);
        putchar(' '); for (size_t j = 0; j < z; j++) printf("%02x", o[j]);
        putchar('\n');
    }
}
int main(int ac, char **av) {
    if (ac == 2 && !strcmp(av[1], "--emit")) { emit(); return 0; }
    CHECK(ac >= 2); int part = ac > 2 ? atoi(av[2]) : -1;
    vectors(av[1]);
    if (part < 0 || part == 0) exhaustive();
    if (part < 0 || part == 1) random_and_extremes();
    if (part < 0 || part == 2) corruption();
    printf("rice: %llu checks passed (part %d)\n", (unsigned long long)checks, part);
    return 0;
}
