/* R12: size and speed of src/bwt. STRONG=1 selects the dense stage. usage: bwtbench THREADS FILE... (16 MiB blocks, median of 5 decodes, every one compared) */
#include "bwt/bwt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
void *aer_alloc(const aer_allocator *a, size_t n) { (void)a; return malloc(n); }
void aer_dealloc(const aer_allocator *a, void *p) { (void)a; free(p); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
int main(int ac, char **av) { int T = atoi(av[1]); double te = 0, td = 0; uint64_t tn = 0, tz = 0;
    for (int a = 2; a < ac; a++) { FILE *f = fopen(av[a], "rb"); fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f); uint8_t *x = malloc(n), *z = malloc(n), *o = malloc(n); if (fread(x, 1, n, f) != n) return 1; fclose(f); size_t tot = 0; double e = 0, d = 0; int skip = 0;
        for (size_t p = 0; p < n; p += BWT_MAX_RAW) { uint32_t k = (uint32_t)(n - p < BWT_MAX_RAW ? n - p : BWT_MAX_RAW); double c = now(); size_t r = aer_bwt_encode(NULL, T, getenv("STRONG") != NULL, x + p, k, z, k - 1); e += now() - c; if (!r) { skip++; tot += k; continue; } tot += r;
            double v[5]; for (int i = 0; i < 5; i++) { memset(o + p, 0, k); c = now(); if (aer_bwt_decode(NULL, T, z, r, o + p, k)) { puts("BAD"); return 1; } v[i] = now() - c; if (memcmp(o + p, x + p, k)) { puts("MISMATCH"); return 1; } } for (int i = 0; i < 5; i++) for (int j = i + 1; j < 5; j++) if (v[j] < v[i]) { double y = v[i]; v[i] = v[j]; v[j] = y; } d += v[2]; }
        printf("%s %zu -> %zu enc %.0f dec %.0f MB/s%s\n", strrchr(av[a], '/') + 1, n, tot, n / e / 1e6, n / d / 1e6, skip ? " (blocks skipped)" : ""); fflush(stdout); tn += n; tz += tot; te += e; td += d; free(x); free(z); free(o); }
    printf("TOTAL %llu -> %llu enc %.0f dec %.0f MB/s\n", (unsigned long long)tn, (unsigned long long)tz, tn / te / 1e6, tn / td / 1e6); return 0; }
