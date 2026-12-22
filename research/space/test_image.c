/* S3-S5 tests. usage: test_image [part]   0 wavelets, 1 LOCO, 2 inter-band, 3 corruption
   test_image --emit prints the regression vectors in vectors/image.txt: kind w h bits flags samples output */
#include "image.h"
#include <stdio.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static uint32_t S = 88172645u;
static uint32_t rnd(void) { S ^= S << 13; S ^= S >> 17; S ^= S << 5; return S; }
static uint64_t checks;
static void wavelets(void) {
    int32_t v[64], o[64], t[64];
    /* every signal of length 1..7 over five values, incl. negatives; every filter */
    for (int f = 0; f < W_COUNT; f++) for (size_t n = 1; n <= 7; n++) {
        uint32_t lim = 1; for (size_t i = 0; i < n; i++) lim *= 5;
        for (uint32_t c = 0; c < lim; c++) {
            uint32_t q = c; for (size_t i = 0; i < n; i++) { o[i] = (int32_t)(q % 5) * 7 - 15; q /= 5; }
            memcpy(v, o, sizeof v); wav_fwd(v, n, f, t); wav_inv(v, n, f, t); CHECK(!memcmp(v, o, n * 4)); checks++;
        }
    }
    for (int f = 0; f < W_COUNT; f++) for (size_t n = 1; n <= 64; n++) for (int r = 0; r < 50; r++) { /* 16-bit extremes */
        for (size_t i = 0; i < n; i++) o[i] = r < 2 ? (int32_t)((i + (size_t)r) & 1) * 65535 : (int32_t)(rnd() & 65535);
        memcpy(v, o, sizeof v); wav_fwd(v, n, f, t); wav_inv(v, n, f, t); CHECK(!memcmp(v, o, n * 4)); checks++;
    }
    /* CCSDS 122 Eq. 10-11, evaluated literally for even length, must invert our forward transform */
    for (int r = 0; r < 20000; r++) {
        int N = 3 + (int)(rnd() % 10), n = 2 * N; int32_t x[32], *C = v, *D = v + N;
        for (int i = 0; i < n; i++) o[i] = (int32_t)(rnd() & 4095);
        memcpy(v, o, sizeof v); wav_fwd(v, (size_t)n, W_97M, t);
        x[0] = C[0] + fdiv(-D[0] + 1, 1);
        for (int j = 1; j < N; j++) x[2 * j] = C[j] + fdiv(-(D[j - 1] + D[j]) + 2, 2);
        x[1] = D[0] + fdiv(9 * (x[0] + x[2]) - (x[2] + x[4]) + 8, 4);
        for (int j = 1; j <= N - 3; j++) x[2 * j + 1] = D[j] + fdiv(9 * (x[2 * j] + x[2 * j + 2]) - (x[2 * j - 2] + x[2 * j + 4]) + 8, 4);
        x[2 * N - 3] = D[N - 2] + fdiv(9 * (x[2 * N - 4] + x[2 * N - 2]) - (x[2 * N - 6] + x[2 * N - 2]) + 8, 4);
        x[2 * N - 1] = D[N - 1] + fdiv(9 * x[2 * N - 2] - x[2 * N - 4] + 4, 3);
        CHECK(!memcmp(x, o, (size_t)n * 4)); checks++;
    }
    for (int f = 0; f < W_COUNT; f++) for (size_t w = 1; w <= 17; w++) for (size_t h = 1; h <= 17; h++) for (unsigned l = 0; l <= 5; l++) {
        int32_t *a = malloc(w * h * 4), *b = malloc(w * h * 4); uint8_t out[8000]; CHECK(a && b);
        for (size_t i = 0; i < w * h; i++) a[i] = b[i] = (int32_t)(rnd() & 4095);
        CHECK(!wav2d(a, w, h, l, f, 0));
        BitW bw = {.p = out, .cap = sizeof out}; CHECK(!wav_code(a, w, h, l, &bw, NULL)); bw_flush(&bw); CHECK(!bw.err);
        BitR br = {.p = out, .n = bw.n}; memset(a, 0x55, w * h * 4); CHECK(!wav_code(a, w, h, l, NULL, &br));
        CHECK(!wav2d(a, w, h, l, f, 1) && !memcmp(a, b, w * h * 4)); free(a); free(b); checks++;
    }
}
static void fill(uint16_t *x, size_t n, unsigned b, int shape) {
    uint32_t m = (1u << b) - 1;
    for (size_t i = 0; i < n; i++) x[i] = (uint16_t)(shape == 0 ? 0 : shape == 1 ? (i & 1) * m : shape == 2 ? rnd() & m : shape == 3 ? i / 5 & m
        : shape == 4 ? (rnd() % 50 ? m / 2 : m) : m / 2 + rnd() % 5 - 2 * (m / 2 > 2));
    for (size_t i = 0; i < n; i++) x[i] &= (uint16_t)m;
}
static void loco(void) {
    static const unsigned d[] = {2, 8, 10, 12, 16};
    for (int bi = 0; bi < 5; bi++) for (int s = 0; s < 6; s++) for (unsigned fl = 0; fl < 8; fl++)
        for (size_t w = 1; w <= 33; w += w < 4 ? 1 : 7) for (size_t h = 1; h <= 9; h += 2) {
            size_t n = w * h; uint16_t *x = malloc(n * 2), *y = malloc(n * 2); uint8_t out[4096]; CHECK(x && y); fill(x, n, d[bi], s);
            BitW bw = {.p = out, .cap = sizeof out}; CHECK(!loco_code(x, w, h, d[bi], fl, &bw, NULL)); bw_flush(&bw); CHECK(!bw.err);
            uint8_t *g = malloc(bw.n + 1); CHECK(g); memcpy(g, out, bw.n); BitR br = {.p = g, .n = bw.n};
            CHECK(!loco_code(y, w, h, d[bi], fl, NULL, &br) && !memcmp(x, y, n * 2)); free(x); free(y); free(g); checks++;
        }
    for (uint32_t v = 0; v < 1u << 18; v++) { /* every 3x3 image of 2-bit samples, all tools on */
        uint16_t x[9], y[9]; uint8_t o[128]; for (int i = 0; i < 9; i++) x[i] = v >> 2 * i & 3;
        BitW bw = {.p = o, .cap = 128}; CHECK(!loco_code(x, 3, 3, 2, 7, &bw, NULL)); bw_flush(&bw); BitR br = {.p = o, .n = bw.n};
        CHECK(!bw.err && !loco_code(y, 3, 3, 2, 7, NULL, &br) && !memcmp(x, y, 18)); checks++;
    }
}
static void spectral(void) {
    static const unsigned d[] = {2, 8, 12, 16};
    for (int bi = 0; bi < 4; bi++) for (int s = 0; s < 6; s++) for (unsigned P = 0; P <= 15; P += 5) for (unsigned om = 4; om <= 19; om += 5)
        for (size_t w = 2; w <= 9; w += 3) for (size_t h = 1; h <= 7; h += 3) {
            size_t b = w * h, Z = 4; uint16_t *x = malloc(b * Z * 2), *y = calloc(b * Z, 2); uint32_t *u = malloc(b * 4); CHECK(x && y && u);
            fill(x, b * Z, d[bi], s); SpecCfg c = {d[bi], P, om, -6, 9, 4, (unsigned)(h + w) & 1};
            for (size_t z = 0; z < Z; z++) { CHECK(!spec_band(x, w, h, z, &c, u, 0)); for (size_t i = 0; i < b; i++) CHECK(u[i] < 1u << d[bi]); CHECK(!spec_band(y, w, h, z, &c, u, 1)); }
            CHECK(!memcmp(x, y, b * Z * 2)); free(x); free(y); free(u); checks++;
        }
}
static void corruption(void) {
    enum { W = 24, H = 16 }; uint16_t x[W * H], y[W * H]; uint8_t o[4096]; uint64_t bad = 0, ok = 0;
    for (int i = 0; i < W * H; i++) x[i] = (uint16_t)(100 + i / W * 2 + (i % W > 12 ? 0 : rnd() % 9));
    BitW bw = {.p = o, .cap = sizeof o}; CHECK(!loco_code(x, W, H, 8, 7, &bw, NULL)); bw_flush(&bw);
    int32_t v[W * H]; uint8_t p[4096]; BitW w2 = {.p = p, .cap = sizeof p}; for (int i = 0; i < W * H; i++) v[i] = x[i];
    CHECK(!wav2d(v, W, H, 3, W_53, 0) && !wav_code(v, W, H, 3, &w2, NULL)); bw_flush(&w2);
    for (size_t i = 0; i < bw.n; i++) { uint8_t *g = malloc(i + 1); CHECK(g); memcpy(g, o, i); BitR r = {.p = g, .n = i}; CHECK(loco_code(y, W, H, 8, 7, NULL, &r)); free(g); checks++; }
    for (size_t i = 0; i < w2.n; i++) { uint8_t *g = malloc(i + 1); CHECK(g); memcpy(g, p, i); BitR r = {.p = g, .n = i}; CHECK(wav_code(v, W, H, 3, NULL, &r)); free(g); checks++; }
    for (size_t b = 0; b < bw.n * 8; b++) { uint8_t *g = malloc(bw.n); CHECK(g); memcpy(g, o, bw.n); g[b / 8] ^= (uint8_t)(1 << b % 8); BitR r = {.p = g, .n = bw.n}; if (loco_code(y, W, H, 8, 7, NULL, &r)) bad++; else ok++; free(g); checks++; }
    for (size_t b = 0; b < w2.n * 8; b++) { uint8_t *g = malloc(w2.n); CHECK(g); memcpy(g, p, w2.n); g[b / 8] ^= (uint8_t)(1 << b % 8); BitR r = {.p = g, .n = w2.n}; if (!wav_code(v, W, H, 3, NULL, &r)) CHECK(!wav2d(v, W, H, 3, W_53, 1)); free(g); checks++; }
    for (int t = 0; t < 100000; t++) { uint8_t g[64]; for (int i = 0; i < 64; i++) g[i] = (uint8_t)rnd(); BitR r = {.p = g, .n = 64}; (void)loco_code(y, W, H, 8, 7, NULL, &r); r = (BitR){.p = g, .n = 64}; (void)wav_code(v, W, H, 3, NULL, &r); checks++; }
    { /* legal-looking streams with extreme coefficients must be rejected without signed overflow */
        enum { N = 4096 }; static int32_t a[N]; static uint8_t q[N * 8]; int rej = 0;
        for (int i = 0; i < N; i++) a[i] = 1 << 23;
        BitW b = {.p = q, .cap = sizeof q}; CHECK(!coef_code(a, N, 0, 0, N, 1, &b, NULL)); bw_flush(&b); CHECK(!b.err);
        BitR r = {.p = q, .n = b.n}; CHECK(wav_code(a, N, 1, 0, NULL, &r)); checks++;
        for (int f = 0; f < W_COUNT; f++) for (int t = 0; t < 20; t++) { for (int i = 0; i < N; i++) a[i] = (rnd() & 1 ? 1 : -1) * (1 << 23); rej += wav2d(a, 64, 64, 6, f, 1) != 0; checks++; }
        CHECK(rej); }
    { /* lost segment: four strips, strip 2 destroyed. The others stay exact; the image does NOT count as recovered. */
        uint8_t q[4][2048]; size_t n[4]; memset(y, 0, sizeof y);
        for (int s = 0; s < 4; s++) { BitW b = {.p = q[s], .cap = 2048}; CHECK(!loco_code(x + s * 4 * W, W, 4, 8, 7, &b, NULL)); bw_flush(&b); n[s] = b.n; }
        for (size_t i = 0; i < n[2]; i++) q[2][i] = 0;
        int good = 0; for (int s = 0; s < 4; s++) { BitR r = {.p = q[s], .n = n[s]}; good += !loco_code(y + s * 4 * W, W, 4, 8, 7, NULL, &r) && !memcmp(x + s * 4 * W, y + s * 4 * W, 8 * W); }
        CHECK(good == 3); printf("segment loss: 3 of 4 strips exact, 75%% of samples recovered\n"); checks++; }
    uint32_t u[W * H]; SpecCfg c = {8, 0, 13, -1, 3, 6, 0}; for (int t = 0; t < 2000; t++) { for (int i = 0; i < W * H; i++) u[i] = rnd() % 300; (void)spec_band(y, W, H, 0, &c, u, 1); checks++; }
    printf("LOCO bit flips: %llu rejected, %llu accepted with other samples\n", (unsigned long long)bad, (unsigned long long)ok);
}
static void hex16(const uint16_t *x, size_t n) { for (size_t i = 0; i < n; i++) printf("%04x", x[i]); }
static void emit(void) { /* encoder output, so these pin the format; round trips are what prove it */
    enum { W = 6, H = 4 }; uint16_t x[W * H * 2]; uint8_t o[1024]; int32_t v[W * H]; uint32_t u[W * H];
    for (int i = 0; i < W * H * 2; i++) x[i] = (uint16_t)(20 + i % W * 3 + i / W * 2 + (i * 7 % 5) + (i == 9 ? 100 : 0));
    for (unsigned fl = 0; fl < 8; fl++) { BitW b = {.p = o, .cap = sizeof o}; CHECK(!loco_code(x, W, H, 8, fl, &b, NULL)); bw_flush(&b); printf("loco %d %d 8 %u ", W, H, fl); hex16(x, W * H); putchar(' '); for (size_t i = 0; i < b.n; i++) printf("%02x", o[i]); putchar('\n'); }
    for (int f = 0; f < W_COUNT; f++) { for (int i = 0; i < W * H; i++) v[i] = x[i]; BitW b = {.p = o, .cap = sizeof o}; CHECK(!wav2d(v, W, H, 2, f, 0) && !wav_code(v, W, H, 2, &b, NULL)); bw_flush(&b); printf("wavelet-%s %d %d 8 2 ", wav_name[f], W, H); hex16(x, W * H); putchar(' '); for (size_t i = 0; i < b.n; i++) printf("%02x", o[i]); putchar('\n'); }
    for (unsigned col = 0; col < 2; col++) { SpecCfg c = {8, 3, 13, -1, 3, 6, col}; for (size_t z = 0; z < 2; z++) { CHECK(!spec_band(x, W, H, z, &c, u, 0)); printf("interband-band%zu %d %d 8 %u ", z, W, H, col); hex16(x, W * H * 2); putchar(' '); for (int i = 0; i < W * H; i++) printf("%04x", u[i]); putchar('\n'); } }
}
int main(int ac, char **av) {
    if (ac == 2 && !strcmp(av[1], "--emit")) { emit(); return 0; }
    int p = ac > 1 ? atoi(av[1]) : -1;
    if (p < 0 || p == 0) wavelets();
    if (p < 0 || p == 1) loco();
    if (p < 0 || p == 2) spectral();
    if (p < 0 || p == 3) corruption();
    printf("image: %llu checks passed (part %d)\n", (unsigned long long)checks, p); return 0;
}
