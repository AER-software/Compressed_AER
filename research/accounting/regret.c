/* Regret of the level 10 planner (section 3, opportunity accounting). Test-only C17.
   usage: regret FILE...   (each file must fit one plan: at most 64 MiB)
   Codes every file with each model and a grid of thresholds, real bytes, one plan per file and 1 MiB blocks. Compares the planner's
   choice with the smallest result whose decode-cost estimate fits the same budget, and with the smallest of the grid.
   Every winner is decoded and compared. CSV: file,bytes,budget_Mcyc,planner(model,thr,bytes,Mcyc),best within,best of all,tried */
#include "entropy/cm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static const aer_allocator heap; static uint8_t *in, *out, *back; static size_t n;
typedef struct { unsigned m, t; size_t z; double cyc; } Try;
static Try code(unsigned size, unsigned m, unsigned t, int check) {
    aer_cm *c = aer_cm_new(&heap, size | m << 4); CHECK(c); aer_cm_threshold(c, t); static size_t len[64]; size_t k = 0, b = 0; enum { B = 1 << 20 };
    for (size_t p = 0; p < n; p += B, b++) { size_t e = p + B < n ? p + B : n; len[b] = aer_cm_encode(c, in, 0, (uint32_t)p, (uint32_t)e, out + k, e - p + (e - p) / 8 + 64); CHECK(len[b]); k += len[b]; }
    Try r = {m, t, k + 8 * b, (double)aer_cm_cycles(c) / 1e6};
    if (check) { aer_cm_reset(c); size_t q = 0; b = 0; for (size_t p = 0; p < n; p += B, b++) { size_t e = p + B < n ? p + B : n; CHECK(aer_cm_decode(c, out + q, len[b], back, 0, (uint32_t)p, (uint32_t)e) == AER_OK); q += len[b]; } CHECK(!memcmp(in, back, n)); }
    aer_cm_free(c); return r;
}
int main(int ac, char **av) {
    static const uint8_t grid[] = {0, 64, 120, 160, 192, 216, 228, 236, 242, 246, 250}; puts("file,bytes,budget_mcyc,plan_model,plan_thr,plan_bytes,plan_mcyc,best_model,best_thr,best_bytes,best_mcyc,free_model,free_thr,free_bytes,free_mcyc");
    for (int a = 1; a < ac; a++) {
        FILE *f = fopen(av[a], "rb"); CHECK(f && !fseek(f, 0, SEEK_END)); n = (size_t)ftell(f); rewind(f); CHECK(n && n <= (size_t)64 << 20); in = malloc(n); out = malloc(n + n / 8 + 8192); back = malloc(n); CHECK(in && out && back && fread(in, 1, n, f) == n); fclose(f);
        unsigned size = aer_cm_size_code(n), m = 0, t = 0; if (size > 8) size = 8;
        uint64_t budget = 270 * (uint64_t)n + 540000000; aer_cm_tally y = {0}; aer_cm *z = aer_cm_new(&heap, size); CHECK(z); aer_cm_probe(z, in, 0, 0, (uint32_t)n, &y); aer_cm_free(z); aer_cm_choose(&y, budget, 0, &m, &t);
        Try p = code(size, m, t, 1), b = p, o = p;
        for (unsigned i = 0; i < 4; i++) for (size_t g = 0; g < sizeof grid; g++) { Try r = code(size, i, grid[g], 0); if (r.z < o.z) o = r; if (r.cyc <= (double)budget / 1e6 && r.z < b.z) b = r; }
        CHECK(code(size, b.m, b.t, 1).z == b.z && code(size, o.m, o.t, 1).z == o.z);
        const char *nm = strrchr(av[a], '/'); printf("%s,%zu,%.0f", nm ? nm + 1 : av[a], n, (double)budget / 1e6); const Try *r[] = {&p, &b, &o}; for (int i = 0; i < 3; i++) printf(",%u,%u,%zu,%.0f", r[i]->m, r[i]->t, r[i]->z, r[i]->cyc);
        puts(""); fflush(stdout); free(in); free(out); free(back); }
    return 0;
}
