/* R13, first step: ideal code length of BWT runs under binary decisions with logistic mixing. usage: bwtcost3 BLOCK_MIB FILE... */
#include "libsais.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { NI = 6 }; static double bits, part[2]; static uint64_t dec, runs; static float st[4096]; static float sq(float x) { return x > 20 ? 1 : x < -20 ? 0 : 1 / (1 + expf(-x)); }
typedef uint16_t P; static float w[2][8192][NI]; static uint16_t apm[2][65536][33];
static void bit(int k, P **q, const int *rate, unsigned ws, unsigned ac, int b) { float s[NI], x = 0; for (int i = 0; i < NI; i++) { s[i] = st[*q[i] >> 4]; x += s[i] * w[k][ws][i]; } float p = sq(x); if (p < 1 / 8192.f) p = 1 / 8192.f; if (p > 1 - 1 / 8192.f) p = 1 - 1 / 8192.f; float e = (b - p) * 0.02f; for (int i = 0; i < NI; i++) w[k][ws][i] += e * s[i];
    float pos = (fminf(fmaxf(x, -7.99f), 7.99f) + 8) * 2; int j = (int)pos; float f = pos - j; uint16_t *t = apm[k][ac]; float r = (t[j] * (1 - f) + t[j + 1] * f) / 65536; int up = f > .5f ? j + 1 : j; t[up] += ((b ? 65535 : 0) - t[up]) / 64; float o = (p + r) / 2; if (o < 1 / 8192.f) o = 1 / 8192.f; if (o > 1 - 1 / 8192.f) o = 1 - 1 / 8192.f;
    double c = -log2(b ? o : 1 - o); bits += c; part[k] += c; dec++; for (int i = 0; i < NI; i++) *q[i] += ((b ? 65535 : 0) - *q[i]) >> rate[i]; }
static P s0[256], s1[256], s2[256][256], s3[256][256], s4[65536][256], s5[8][8][256], r0[256][64], r1[8][8][64], r2[256][8][64], r3[65536][64], r4[8][8][8][64], r5[256][256][16];
static unsigned lc(unsigned n) { return n < 2 ? 0 : n < 3 ? 1 : n < 5 ? 2 : n < 9 ? 3 : n < 17 ? 4 : n < 65 ? 5 : n < 1025 ? 6 : 7; }
#define F(a) for (size_t i = 0; i < sizeof a / 2; i++) ((P *)a)[i] = 32768
static void block(const uint8_t *T, uint32_t n) { uint8_t *L = malloc(n + 1); int32_t *A = malloc((n + 1) * 4u); if (libsais_bwt(T, L, A, (int32_t)n, 0, NULL) < 0) exit(1); free(A); bits += 8 * 4 * 514;
    F(s0); F(s1); F(s2); F(s3); F(s4); F(s5); F(r0); F(r1); F(r2); F(r3); F(r4); F(r5); for (size_t i = 0; i < sizeof w / 4; i++) ((float *)w)[i] = 0.3f; for (int k = 0; k < 2; k++) for (int i = 0; i < 65536; i++) for (int j = 0; j < 33; j++) apm[k][i][j] = (uint16_t)(65535 * sq((j - 16) / 2.f));
    unsigned p1 = 0, p2 = 0, p3 = 0, l1 = 0, l2 = 0; uint8_t h[256] = {0}, hh[256] = {0};
    for (uint32_t i = 0; i < n;) { unsigned c = L[i]; uint32_t j = i; while (j < n && L[j] == c) j++; unsigned run = j - i, node = 1; runs++; unsigned q12 = p1 << 8 | p2;
        for (int b = 7; b >= 0; b--) { int y = c >> b & 1; P *q[NI] = {&s0[node], &s1[node], &s2[p1][node], &s3[p2][node], &s4[q12][node], &s5[l1][l2][node]}; static const int rt[NI] = {4, 7, 5, 5, 4, 5}; bit(0, q, rt, (l1 * 8 + (p1 == p3) * 64) + (7 - b), node | p1 << 8, y); node = node * 2 + y; }
        /* length: unary class, then the bits below its top bit, the first two modelled */
        unsigned lb = 31 - __builtin_clz(run), at = 0; unsigned same = p2 == c;
#define LEN(y) { P *q[NI] = {&r0[c][at], &r1[l1][same * 4 + (p3 == c)][at], &r2[c][h[c]][at], &r3[(c << 8 | p1)][at], &r4[h[c]][hh[c]][l1][at], &r5[p2][c][at < 16 ? at : 15]}; static const int rt[NI] = {6, 5, 5, 5, 5, 6}; bit(1, q, rt, 1024 + h[c] * 64 + (at < 63 ? at : 63), h[c] * 64 + at, y); }
        for (unsigned u = 0; u <= lb && u < 24; u++) { int y = u < lb; at = u; LEN(y); }
        for (int b = (int)lb - 1; b >= 0; b--) { int y = run >> b & 1; if (b >= (int)lb - 2) { at = 24 + (lb > 7 ? 7 : lb) * 4 + (b == (int)lb - 1 ? 0 : 1 + (run >> (b + 1) & 1)); LEN(y); } else bits++, part[1]++; }
        hh[c] = h[c]; h[c] = (uint8_t)lc(run); l2 = l1; l1 = lc(run); p3 = p2; p2 = p1; p1 = c; i = j; }
    free(L); }
int main(int ac, char **av) { for (int i = 0; i < 4096; i++) { float p = (i + .5f) / 4096; st[i] = logf(p / (1 - p)); } uint32_t B = (uint32_t)(atof(av[1]) * 1048576); double all = 0; uint64_t tb = 0;
    for (int a = 2; a < ac; a++) { FILE *f = fopen(av[a], "rb"); fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f); uint8_t *x = malloc(n); if (fread(x, 1, n, f) != n) return 1; fclose(f); bits = 0; for (size_t p = 0; p < n; p += B) block(x + p, (uint32_t)(n - p < B ? n - p : B)); free(x); if (n > 5000000) printf("%s %.0f ", strrchr(av[a], '/') + 1, bits / 8); fflush(stdout); all += bits / 8; tb += n; }
    printf("\nTOTAL %.0f decisions/byte %.3f; bytes %.0f lengths %.0f KB\n", all, (double)dec / tb, part[0] / 8e3, part[1] / 8e3); return 0; }
