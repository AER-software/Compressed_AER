/* Regret of level 10 as shipped (section 3, opportunity accounting). Test-only C17.
   usage: regret FILE...   (at most 64 MiB each)
   "shipped" is the whole frame from aer_encode. The rivals are one plan per file, coded for real in 1 MiB blocks: every table size the
   planner may pick, 4 models, a grid of thresholds, then bisection to the highest threshold whose decode-cost estimate fits the budget of
   src/aer.c cm_budget, with its cut for contents over 16 MiB. The free choice ignores the budget. Winners are decoded and compared.
   within=0: not even the fastest setting fits the budget, so that row says nothing about the planner. */
#include "aer.h"
#include "entropy/cm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static const aer_allocator heap; static uint8_t *in, *out, *back; static size_t n, framing; /* framing: shipped frame minus its block payloads, charged to every rival */
typedef struct { unsigned size, m, t; size_t z; double cyc; } Try;
static Try code(unsigned size, unsigned m, unsigned t, int check) {
    aer_cm *c = aer_cm_new(&heap, size | m << 4); CHECK(c); aer_cm_threshold(c, t); static size_t len[64]; size_t k = 0, b = 0; enum { B = 1 << 20 };
    for (size_t p = 0; p < n; p += B, b++) { size_t e = p + B < n ? p + B : n; len[b] = aer_cm_encode(c, in, 0, (uint32_t)p, (uint32_t)e, out + k, e - p + (e - p) / 8 + 64); CHECK(len[b]); k += len[b]; }
    Try r = {size, m, t, k + framing, (double)aer_cm_cycles(c) / 1e6};
    if (check) { aer_cm_reset(c); size_t q = 0; b = 0; for (size_t p = 0; p < n; p += B, b++) { size_t e = p + B < n ? p + B : n; CHECK(aer_cm_decode(c, out + q, len[b], back, 0, (uint32_t)p, (uint32_t)e) == AER_OK); q += len[b]; } CHECK(!memcmp(in, back, n)); }
    aer_cm_free(c); return r;
}
int main(int ac, char **av) {
    static const uint8_t grid[] = {0, 64, 120, 160, 192, 216, 228, 236, 242, 246, 250}; enum { G = sizeof grid };
    puts("file,bytes,shipped_bytes,within,best_size,best_model,best_thr,best_bytes,best_mcyc,best_budget_mcyc,regret_bytes,free_size,free_model,free_thr,free_bytes,free_mcyc");
    for (int a = 1; a < ac; a++) {
        FILE *f = fopen(av[a], "rb"); CHECK(f && !fseek(f, 0, SEEK_END)); n = (size_t)ftell(f); rewind(f); CHECK(n && n <= (size_t)64 << 20);
        size_t cap = aer_compress_bound(n) + n / 8 + 8192, z = 0; in = malloc(n); out = malloc(cap); back = malloc(n); CHECK(in && out && back && fread(in, 1, n, f) == n); fclose(f);
        aer_params p; aer_params_init(&p); p.level = 10; p.content_size = n; CHECK(aer_encode(out, cap, &z, in, n, &p) == AER_OK);
        aer_frame_info fi; aer_block_info bi; CHECK(aer_read_frame_info(out, z, &fi) == AER_OK); framing = z;
        for (size_t at = fi.header_size;; at += bi.header_size + bi.payload_len) { CHECK(aer_read_block_info(out + at, z - at, &bi) == AER_OK); framing -= bi.payload_len; if (bi.last) break; }
        unsigned top = aer_cm_size_code(n); if (top > 8) top = 8;
        unsigned low = n > (size_t)1 << 24 ? 6 : top;
        int within = 0; Try b = {0}, o = {0}; double bud = 0, full = 270 * (double)n + 540e6;
        for (unsigned s = top; s + 1 > low; s--) {
            double w = (n > (size_t)1 << 24 ? full * (s > 7 ? .74 : s == 7 ? .82 : .88) : full) / 1e6;
            for (unsigned m = 0; m < 4; m++) {
                int in_t = -1, out_t = 251;
                for (size_t g = 0; g < G || (in_t >= 0 && out_t - in_t > 1); g++) {
                    if (g >= G && out_t == 251) break;
                    unsigned t = g < G ? grid[g] : (unsigned)(in_t + out_t) / 2; Try r = code(s, m, t, 0);
                    if (!o.z || r.z < o.z) o = r;
                    if (r.cyc <= w) { if (!within || r.z < b.z) { b = r; bud = w; } within = 1; if ((int)t > in_t && (int)t < out_t) in_t = (int)t; }
                    else if ((int)t < out_t && (int)t > in_t) out_t = (int)t;
                }
            }
            if (!s) break;
        }
        CHECK((!within || code(b.size, b.m, b.t, 1).z == b.z) && code(o.size, o.m, o.t, 1).z == o.z);
        const char *nm = strrchr(av[a], '/'); printf("%s,%zu,%zu,%d,", nm ? nm + 1 : av[a], n, z, within);
        if (within) printf("%u,%u,%u,%zu,%.0f,%.0f,%zu,", b.size, b.m, b.t, b.z, b.cyc, bud, b.z < z ? z - b.z : 0); else printf(",,,,,,,");
        printf("%u,%u,%u,%zu,%.0f\n", o.size, o.m, o.t, o.z, o.cyc); fflush(stdout); free(in); free(out); free(back);
    }
    return 0;
}
