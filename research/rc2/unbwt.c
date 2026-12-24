/* R02: speed of the inverse BWT with many start points, threads and interleaved chains. Research only; C17, POSIX threads, libsais for the forward transform.
   usage: unbwt FILE BLOCK_MIB
   Text T[0..n) with a virtual sentinel. The transform is split in C chains of equal length whose start rows the encoder would store.
   mode 1: one byte per step. table[i] = next row << 8 | byte (n < 2^24).
   mode 2: two bytes per step. next2[i] is 32 bits; the two bytes come from a search in the 65536 cumulative bigram counts. */
#include "libsais.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void *xm(size_t n) { void *p = NULL; if (posix_memalign(&p, 16384, n)) { fputs("memory\n", stderr); exit(1); } memset(p, 0, n); return p; }
enum { LANES = 16, MAXC = 4096, SH = 10 };
static uint32_t n, prim, *t1, *t2, start[MAXC + 1]; static uint8_t *L, *out; static uint32_t C, len; static uint32_t c2[65537]; static uint16_t *fast; static unsigned fsh;
static atomic_uint job;
/* Chains are taken in groups of LANES and advanced together, so that LANES cache misses overlap. */
static void group1(uint32_t g) {
    uint32_t r[LANES]; uint8_t *o[LANES]; for (int k = 0; k < LANES; k++) { uint32_t c = g * LANES + k; r[k] = start[c]; o[k] = out + (size_t)c * len; }
    const uint32_t *t = t1; for (uint32_t i = 0; i < len; i++) for (int k = 0; k < LANES; k++) { uint32_t v = t[r[k]]; o[k][i] = (uint8_t)v; r[k] = v >> 8; }
}
static void group2(uint32_t g) {
    uint32_t r[LANES]; uint8_t *o[LANES]; for (int k = 0; k < LANES; k++) { uint32_t c = g * LANES + k; r[k] = start[c]; o[k] = out + (size_t)c * len; }
    const uint32_t *t = t2; const uint16_t *f = fast; unsigned s = fsh;
    for (uint32_t i = 0; i < len; i += 2) for (int k = 0; k < LANES; k++) { uint32_t p = r[k], b = f[p >> s]; while (c2[b + 1] <= p) b++; o[k][i] = (uint8_t)(b >> 8); o[k][i + 1] = (uint8_t)b; r[k] = t[p]; }
}
static int mode; static void *work(void *a) { (void)a; for (uint32_t g; (g = atomic_fetch_add(&job, 1)) < C / LANES;) (mode == 1 ? group1 : group2)(g); return NULL; }
int main(int ac, char **av) {
    if (ac < 3) return 2; FILE *f = fopen(av[1], "rb"); if (!f) return 1; n = (uint32_t)atoi(av[2]) << 20; uint8_t *T = xm(n + 8); n = (uint32_t)fread(T, 1, n, f); fclose(f);
    C = 512; len = n / C & ~1u; n = C * len; /* research shortcut: the tail that does not fill the chains is dropped */
    int32_t *sa = xm((n + 1) * 4u); L = xm(n + 1); out = xm(n + 8); double a = now(); if (libsais(T, sa, (int32_t)n, 0, NULL)) return 1; printf("n %u, forward SA one thread %.0f MB/s\n", n, n / (now() - a) / 1e6);
    /* Rows are the n suffixes in order; row of suffix i maps to the row of suffix i+1 (wrapped to 0 at the end). First byte of row = T[sa[row]]. */
    uint32_t *inv = xm((n + 1) * 4u); for (uint32_t i = 0; i < n; i++) inv[sa[i]] = i; for (uint32_t c = 0; c < C; c++) start[c] = inv[c * len];
    t1 = xm((n + 1) * 4u); t2 = xm((n + 1) * 4u); for (uint32_t i = 0; i < n; i++) { uint32_t s = (uint32_t)sa[i], x = s + 1 < n ? inv[s + 1] : 0, y = s + 2 < n ? inv[s + 2] : 0; if (n <= 1u << 24) t1[i] = x << 8 | T[s]; t2[i] = y; }
    for (uint32_t i = 0; i < n; i++) c2[(T[i] << 8 | (i + 1 < n ? T[i + 1] : 0)) + 1]++; for (int i = 0; i < 65536; i++) c2[i + 1] += c2[i];
    fsh = 0; while (n >> fsh > 1u << 17) fsh++; fast = xm(((n >> fsh) + 2) * 2); for (uint32_t p = 0, b = 0; p < n; p += 1u << fsh) { while (c2[b + 1] <= p) b++; fast[p >> fsh] = (uint16_t)b; }
    for (mode = n <= 1u << 24 ? 1 : 2; mode <= 2; mode++) for (int th = 1; th <= 10; th = th == 1 ? 2 : th + 2) {
        double v[7]; for (int rep = 0; rep < 7; rep++) { memset(out, 0, n); job = 0; pthread_t p[16]; a = now(); for (int i = 0; i < th; i++) pthread_create(&p[i], NULL, work, NULL); for (int i = 0; i < th; i++) pthread_join(p[i], NULL); v[rep] = now() - a; if (memcmp(out, T, n)) { puts("MISMATCH"); return 1; } }
        for (int i = 0; i < 7; i++) for (int j = i + 1; j < 7; j++) if (v[j] < v[i]) { double x = v[i]; v[i] = v[j]; v[j] = x; }
        printf("mode %d threads %2d median %.0f MB/s best %.0f\n", mode, th, n / v[3] / 1e6, n / v[0] / 1e6); }
    return 0;
}
