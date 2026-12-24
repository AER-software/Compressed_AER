/* R04: ideal code length of a BWT backend built from adaptive nibble models. Research only.
   usage: bwtcost BLOCK_MIB FILE...
   The transform is written as runs. Each run: the move-to-front rank of its byte (never 0) and its length. Every nibble is priced with the
   mean of two model sets under different contexts, each adapting at its own rate; frequencies are floored as a 15-bit coder would do.
   Entropy segments of 1 MiB of transformed data start with fresh models, so that they can be decoded in parallel. */
#include "libsais.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef SEGK
#define SEGK 1024
#endif
#ifndef FL
#define FL 24
#endif
typedef struct { uint16_t p[16]; uint16_t c; } Nib;
static double bits; static uint64_t nibs; static float lg[32769];
static void up(Nib *m, unsigned s, int rate) { int r = m->c + 1 < rate ? m->c + 1 : rate; m->c++; if (m->c > 60000) m->c = 60000; for (unsigned i = 0; i < 16; i++) { int t = i == s ? 32768 - 15 * FL : FL; m->p[i] += (t - m->p[i]) >> r; } }
static void code(Nib *a, int ra, Nib *b, int rb, unsigned s) { unsigned p = (a->p[s] + b->p[s]) / 2u; bits += 15 - lg[p < 1 ? 1 : p]; nibs++; up(a, s, ra); up(b, s, rb); }
static Nib R1[8][16][3], R2[256][3], RH[2][16], RL[16], N1[256][3], N2[8][32][3], NX[16][8], NY[16];
static void init(void *v, size_t z) { Nib *m = v; for (size_t i = 0; i < z / sizeof *m; i++) for (int k = 0; k < 16; k++) m[i].p[k] = 2048, m[i].c = VAR; }
#define I(x) init(x, sizeof x)
static unsigned cls(unsigned r) { return r < 3 ? r : r < 5 ? 3 : r < 9 ? 4 : r < 17 ? 5 : r < 48 ? 6 : 7; }
static unsigned lc(unsigned n) { return n < 2 ? 0 : n < 3 ? 1 : n < 5 ? 2 : n < 9 ? 3 : n < 17 ? 4 : n < 65 ? 5 : n < 1025 ? 6 : 7; }
static void block(const uint8_t *T, uint32_t n) {
    uint8_t *L = malloc(n + 1); int32_t *A = malloc((n + 1) * 4u); if (libsais_bwt(T, L, A, (int32_t)n, 0, NULL) < 0) exit(1); free(A); bits += 8 * 4 * 514;
    enum { SEG = SEGK << 10 };
    for (uint32_t s = 0; s < n; s += SEG) { uint32_t e = s + SEG < n ? s + SEG : n; uint8_t q[256]; for (int i = 0; i < 256; i++) q[i] = (uint8_t)i;
        I(R1); I(R2); I(RH); I(RL); I(N1); I(N2); I(NX); I(NY); unsigned pr = 1, pr2 = 1, pl = 1, pc = 0; uint8_t hist[256] = {0}; bits += 64;
        for (uint32_t i = s; i < e;) { uint8_t c = L[i]; uint32_t j = i; while (j < e && L[j] == c) j++; uint32_t run = j - i; unsigned r = 0; while (q[r] != c) r++;
            memmove(q + 1, q, r); q[0] = c; unsigned v = r ? r - 1 : 0; /* rank 0 only at the segment start */
            unsigned x = v < 12 ? v : v < 28 ? 12 : v < 92 ? 13 + (v >= 60) : 15; code(&R1[cls(pr)][cls(pr2) + 8 * (pl > 1)][0], 5, &R2[pc][0], 7, x);
            if (x >= 12) { unsigned w = x == 12 ? v - 12 : x < 15 ? v - 28 : v - 92; if (x > 12) code(&RH[x == 15][0], 5, &RH[x == 15][1], 7, x < 15 ? (w & 31) >> 4 : w >> 4); code(&RL[x], 5, &RL[x], 7, w & 15); }
            /* length: 1..11 direct, then 12..15 announce the size of the rest */
            unsigned z = run - 1, y = z < 11 ? z : 11 + (z >= 27) + (z >= 283) + (z >= 4379) + (z >= 65536 * 4); code(&N1[c][0], 5, &N2[cls(r)][hist[c] * 2 + (pl > 2)][0], 6, y);
            if (y >= 11) { unsigned w = z - (y == 11 ? 11 : y == 12 ? 27 : y == 13 ? 283 : y == 14 ? 4379 : 65536 * 4), k = y == 11 ? 1 : y == 12 ? 2 : y == 13 ? 3 : 5; while (k--) code(&NX[y][k], 5, &NX[y][k], 7, w >> 4 * k & 15); }
            hist[c] = (uint8_t)((hist[c] + lc(run) + 1) / 2 * 1); pr2 = pr; pr = r; pl = run; pc = c; i = j; } }
    free(L);
}
int main(int ac, char **av) {
    for (int i = 1; i <= 32768; i++) lg[i] = log2f((float)i); uint32_t B = (uint32_t)atoi(av[1]) << 20; double all = 0; uint64_t tn = 0, tb = 0;
    for (int a = 2; a < ac; a++) { FILE *f = fopen(av[a], "rb"); fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f); uint8_t *x = malloc(n); if (fread(x, 1, n, f) != n) return 1; fclose(f); bits = 0; nibs = 0;
        for (size_t p = 0; p < n; p += B) block(x + p, (uint32_t)(n - p < B ? n - p : B)); free(x); printf("%s,%zu,%.0f,%.3f\n", strrchr(av[a], '/') + 1, n, bits / 8, (double)nibs / n); fflush(stdout); all += bits / 8; tn += nibs; tb += n; }
    printf("TOTAL,%llu,%.0f,%.3f\n", (unsigned long long)tb, all, (double)tn / tb); return 0;
}
