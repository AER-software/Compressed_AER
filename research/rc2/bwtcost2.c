/* R11: ideal code length of BWT runs coded as three nibbles (byte high, byte low, length) without move-to-front.
   usage: bwtcost2 BLOCK_MIB FILE...   -DRA= -DRB= -DRC= set the adaptation rates. */
#include "libsais.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef RA
#define RA 4
#define RB 5
#define RC 6
#endif
#define FL 12
typedef struct { uint16_t p[16]; } Nib; static double bits, part[4]; static uint64_t nibs, runs; static float lg[32769];
static void up(Nib *m, unsigned s, int r) { for (unsigned i = 0; i < 16; i++) { int t = i == s ? 32768 - 15 * FL : FL; m->p[i] += (t - m->p[i]) >> r; } }
static void code(int k, Nib *a, int ra, Nib *b, int rb, unsigned s) { unsigned p = (a->p[s] + b->p[s]) / 2u; double c = 15 - lg[p < 1 ? 1 : p]; bits += c; part[k] += c; nibs++; up(a, s, ra); up(b, s, rb); }
#ifndef V
#define V 0
#endif
/* three or four models: weighted mean */
static void code3(int k, Nib *a, int ra, Nib *b, int rb, Nib *c, int rc, unsigned s) { unsigned p = V == 1 ? (a->p[s] + b->p[s] + 2u * c->p[s]) / 4 : V == 2 ? (2u * a->p[s] + b->p[s] + c->p[s]) / 4 : (a->p[s] + 2u * b->p[s] + c->p[s]) / 4; double z = 15 - lg[p < 1 ? 1 : p]; bits += z; part[k] += z; nibs++; up(a, s, ra); up(b, s, rb); up(c, s, rc); }
static struct M { Nib H3[4096], L3[4096][16]; Nib H1[256], H2[8][8], L1[256][16], L2[16][8], N1[256][8], N2[8][8][4], NX[16][8]; } M, M0;
static unsigned lc(unsigned n) { return n < 2 ? 0 : n < 3 ? 1 : n < 5 ? 2 : n < 9 ? 3 : n < 17 ? 4 : n < 65 ? 5 : n < 1025 ? 6 : 7; }
static void block(const uint8_t *T, uint32_t n) {
    uint8_t *L = malloc(n + 1); int32_t *A = malloc((n + 1) * 4u); if (libsais_bwt(T, L, A, (int32_t)n, 0, NULL) < 0) exit(1); free(A); bits += 8 * 4 * 514;
    enum { SEG = 1 << 20 };
    for (uint32_t s = 0; s < n; s += SEG) { uint32_t e = s + SEG < n ? s + SEG : n; M = M0; bits += 8 * 24; unsigned p1 = 0, l1 = 0, l2 = 0, p2 = 0; uint8_t h[256] = {0};
        for (uint32_t i = s; i < e;) { uint8_t c = L[i]; uint32_t j = i; while (j < e && L[j] == c) j++; unsigned run = j - i; runs++;
            unsigned q = V == 4 ? (p1 * 16 + (p2 & 15)) : (p1 * 0x9E5u ^ p2 * 0x3B1u) & 4095;
            if (V >= 1 && V <= 3) { code3(0, &M.H2[l1][l2], RA, &M.H1[p1], RB, &M.H3[q], RB, c >> 4); code3(1, &M.L2[c >> 4][l1], RA, &M.L1[p1][c >> 4], RB, &M.L3[q][c >> 4], RB, c & 15); }
            else if (V == 5) { code(0, &M.H2[l1][l2], RA, &M.H3[q], RB, c >> 4); code(1, &M.L2[c >> 4][l1], RA, &M.L3[q][c >> 4], RB, c & 15); }
            else if (V == 6) { code(0, &M.H1[p1], RB, &M.H3[q], RB, c >> 4); code(1, &M.L1[p1][c >> 4], RB, &M.L3[q][c >> 4], RB, c & 15); }
            else { code(0, &M.H2[l1][l2], RA, &M.H1[p1], RB, c >> 4); code(1, &M.L2[c >> 4][l1], RA, &M.L1[p1][c >> 4], RB, c & 15); }
            unsigned z = run - 1, y = z < 11 ? z : 11 + (z >= 27) + (z >= 283) + (z >= 4379) + (z >= 262144); code(2, &M.N1[c][h[c]], RB, &M.N2[l1][h[c]][p2 == c], RC, y);
            if (y >= 11) { unsigned w = z - (y == 11 ? 11 : y == 12 ? 27 : y == 13 ? 283 : y == 14 ? 4379 : 262144), k = y == 11 ? 1 : y == 12 ? 2 : y == 13 ? 3 : 5; while (k--) code(3, &M.NX[y][k], 5, &M.NX[y][k], 7, w >> 4 * k & 15); }
            h[c] = (uint8_t)lc(run); l2 = l1; l1 = lc(run); p2 = p1; p1 = c; i = j; } }
    free(L);
}
int main(int ac, char **av) {
    for (int i = 1; i <= 32768; i++) lg[i] = log2f((float)i); for (size_t i = 0; i < sizeof M0 / sizeof(Nib); i++) for (int k = 0; k < 16; k++) ((Nib *)&M0)[i].p[k] = 2048;
    uint32_t B = (uint32_t)atoi(av[1]) << 20; double all = 0; uint64_t tb = 0;
    for (int a = 2; a < ac; a++) { FILE *f = fopen(av[a], "rb"); fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f); uint8_t *x = malloc(n); if (fread(x, 1, n, f) != n) return 1; fclose(f); bits = 0; for (size_t p = 0; p < n; p += B) block(x + p, (uint32_t)(n - p < B ? n - p : B)); free(x); if (n > 5000000) printf("%s %.0f ", strrchr(av[a], '/') + 1, bits / 8); fflush(stdout); all += bits / 8; tb += n; }
    printf("\nTOTAL %.0f nibbles/byte %.3f runs/byte %.3f; hi %.0f lo %.0f len %.0f ext %.0f KB\n", all, (double)nibs / tb, (double)runs / tb, part[0] / 8e3, part[1] / 8e3, part[2] / 8e3, part[3] / 8e3); return 0;
}
