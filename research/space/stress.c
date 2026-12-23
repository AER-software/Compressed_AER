/* Section 8.3 stress cases that need structure: missing channels, variable-width rows, shuffled rows,
   and the S5 drift generator for text.  stress test | stress shuffle|drop|swap SEED < in > out
   shuffle: random field order per line; drop: each field missing with chance 1/8; swap: one fixed new order per file. */
#include "image.h"
#include <stdio.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static uint32_t S = 88172645u;
static uint32_t rnd(void) { S ^= S << 13; S ^= S >> 17; S ^= S << 5; return S; }
enum { W = 12, H = 10, Z = 5, B = W * H };
static uint64_t checks;
static size_t cube(uint16_t *x, size_t z) { /* round trip through the inter-band coder; returns total code cost */
    static uint32_t u[B]; static uint16_t y[B * Z]; size_t s = 0; memset(y, 0xff, sizeof y);
    for (unsigned P = 0; P <= 3; P++) for (unsigned col = 0; col < 2; col++) { SpecCfg c = {12, P, 13, -1, 3, 6, col};
        for (size_t i = 0; i < z; i++) { CHECK(!spec_band(x, W, H, i, &c, u, 0)); for (int j = 0; j < B; j++) s += u[j]; CHECK(!spec_band(y, W, H, i, &c, u, 1)); }
        CHECK(!memcmp(x, y, z * B * 2)); checks++; }
    return s;
}
static void channels(void) {
    for (int t = 0; t < 200; t++) { static uint16_t x[B * Z], g[B * Z];
        for (int z = 0; z < Z; z++) for (int i = 0; i < B; i++) x[z * B + i] = (uint16_t)(1000 + 20 * z + i % W * 30 + i / W * 9 + (int)(rnd() % 16));
        size_t full = cube(x, Z);
        for (int m = 0; m < Z; m++) { /* channel m filled with zero, filled with the maximum, or absent from the cube */
            memcpy(g, x, sizeof g); memset(g + m * B, 0, B * 2); cube(g, Z);
            for (int i = 0; i < B; i++) g[m * B + i] = 4095;
            cube(g, Z);
            memmove(g + m * B, x + (m + 1) * B, (size_t)(Z - 1 - m) * B * 2); CHECK(cube(g, Z - 1) < full + full / 2); }
    }
}
/* Ragged rows: a Rice-coded width list, then a rectangle whose missing samples repeat the sample above, which the decoder drops. */
static void ragged(void) {
    for (int t = 0; t < 20000; t++) { uint16_t w[H], g[B], y[B], w2[H]; uint8_t o[2048], q[256]; size_t h = 1 + rnd() % H, mx = 0; RiceCfg c = {8, P_PREV, M_BOUND, 0, 1, 1};
        for (size_t r = 0; r < h; r++) { w[r] = (uint16_t)(t % 3 ? rnd() % (W + 1) : r % 2 * W); if (w[r] > mx) mx = w[r]; }
        for (size_t r = 0; r < h; r++) for (size_t i = 0; i < mx; i++) g[r * mx + i] = i < w[r] ? (uint16_t)(rnd() & (t & 1 ? 255 : 7)) : r ? g[(r - 1) * mx + i] : 0;
        size_t n = rice_encode(w, h, &c, q, sizeof q, NULL); CHECK(n); BitW bw = {.p = o, .cap = sizeof o};
        CHECK(!loco_code(g, mx, mx ? h : 0, 8, (unsigned)t % 8, &bw, NULL)); bw_flush(&bw); CHECK(!bw.err);
        CHECK(!rice_decode(q, n, w2, h) && !memcmp(w, w2, h * 2)); size_t m2 = 0; for (size_t r = 0; r < h; r++) if (w2[r] > m2) m2 = w2[r];
        BitR br = {.p = o, .n = bw.n}; CHECK(!loco_code(y, m2, m2 ? h : 0, 8, (unsigned)t % 8, NULL, &br));
        for (size_t r = 0; r < h; r++) CHECK(!memcmp(g + r * mx, y + r * m2, w2[r] * 2u)); checks++;
        if (bw.n) { BitR cut = {.p = o, .n = bw.n - 1}; CHECK(loco_code(y, m2, h, 8, (unsigned)t % 8, NULL, &cut)); checks++; } }
}
static void rows(void) { /* the same rows in random order must still round trip, and cost more */
    size_t a = 0, b = 0;
    for (int t = 0; t < 500; t++) { uint16_t x[B], s[B], y[B]; for (int i = 0; i < B; i++) x[i] = (uint16_t)(i / W * 20 + rnd() % 3);
        int p[H]; for (int i = 0; i < H; i++) p[i] = i;
        for (int i = H - 1; i > 0; i--) { int j = (int)(rnd() % (unsigned)(i + 1)), v = p[i]; p[i] = p[j]; p[j] = v; }
        for (int r = 0; r < H; r++) memcpy(s + r * W, x + p[r] * W, W * 2);
        for (int k = 0; k < 2; k++) { uint8_t o[1024]; BitW w = {.p = o, .cap = sizeof o}; CHECK(!loco_code(k ? s : x, W, H, 8, 7, &w, NULL)); bw_flush(&w); BitR r = {.p = o, .n = w.n};
            CHECK(!w.err && !loco_code(y, W, H, 8, 7, NULL, &r) && !memcmp(y, k ? s : x, sizeof y)); *(k ? &b : &a) += w.n; checks++; } }
    CHECK(b > a);
}
static int drift(const char *mode) {
    static char l[1 << 20]; int ord[64], first = 1;
    while (fgets(l, sizeof l, stdin)) { size_t n = strlen(l); int nl = n && l[n - 1] == '\n'; if (nl) l[--n] = 0;
        char *f[64]; int k = 0; for (char *p = l; k < 64; p++) { f[k++] = p; if (k == 64 || !(p = strchr(p, ' '))) break; *p = 0; }
        if (first || *mode == 's') if (first || mode[1] == 'h') { first = 0; for (int i = 0; i < 64; i++) ord[i] = i;
            for (int i = (mode[1] == 'h' ? k : 64) - 1; i > 0; i--) { int j = (int)(rnd() % (unsigned)(i + 1)), v = ord[i]; ord[i] = ord[j]; ord[j] = v; } }
        int out = 0; for (int i = 0; i < 64; i++) { int j = *mode == 'd' ? i : ord[i]; if (j >= k || (*mode == 'd' && !(rnd() & 7))) continue;
            if (out++) putchar(' ');
            fputs(f[j], stdout); }
        if (nl) putchar('\n'); }
    return ferror(stdin) || fflush(stdout);
}
int main(int ac, char **av) {
    if (ac == 3 && (!strcmp(av[1], "shuffle") || !strcmp(av[1], "drop") || !strcmp(av[1], "swap"))) { S ^= (uint32_t)strtoul(av[2], NULL, 10) * 2654435761u; if (!S) S = 1; return drift(av[1]); }
    CHECK(ac == 2 && !strcmp(av[1], "test")); channels(); ragged(); rows(); printf("stress: %llu checks passed\n", (unsigned long long)checks); return 0;
}
