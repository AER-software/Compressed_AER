/* Round-trips files through the CM block codec: cmtest [-c cfg] [-b blocklog] [-e] file...
   Prints bytes, CPU ns per input byte for each direction and codec heap. -e skips decoding. */
#include "entropy/cm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef AER_HAVE_LIB
void *aer_alloc(const aer_allocator *a, size_t n) { return a->alloc ? a->alloc(a->opaque, n) : malloc(n); }
void aer_dealloc(const aer_allocator *a, void *p) { if (a->free) a->free(a->opaque, p); else free(p); }
#endif
#ifdef __APPLE__
#include <libproc.h>
#include <unistd.h>
static double pcyc, pins;                /* performance-core share, cumulative */
/* Cycles and instructions depend far less on machine load than time does. */
static void counters(double *cyc, double *ins)
{
    struct rusage_info_v6 r;
    proc_pid_rusage(getpid(), RUSAGE_INFO_V6, (rusage_info_t *)&r);
    *cyc = (double)r.ri_cycles; *ins = (double)r.ri_instructions;
    pcyc = (double)r.ri_pcycles; pins = (double)r.ri_pinstructions;
}
#else
static void counters(double *cyc, double *ins) { *cyc = *ins = 0; }
#endif
static const aer_allocator heap;
static double cpu(void) { struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return (double)t.tv_sec * 1e9 + (double)t.tv_nsec; }
int main(int argc, char **argv)
{
    unsigned model = 0, cfg = 99, blog = 24;
    unsigned thr = 242, budget = 0;
    uint64_t startup = 0;
    int enc_only = 0, a = 1;
    for (; a < argc && argv[a][0] == '-'; a++) {
        if (argv[a][1] == 'c') cfg = (unsigned)strtoul(argv[++a], NULL, 0);
        else if (argv[a][1] == 'b') blog = (unsigned)atoi(argv[++a]);
        else if (argv[a][1] == 'e') enc_only = 1;
        else if (argv[a][1] == 'B') budget = (unsigned)atoi(argv[++a]);
        else if (argv[a][1] == 'S') startup = strtoull(argv[++a], NULL, 0);
        else if (argv[a][1] == 't') thr = (unsigned)atoi(argv[++a]);
        else if (argv[a][1] == 'm') model = (unsigned)atoi(argv[++a]) << 4;
    }
    for (; a < argc; a++) {
        FILE *f = fopen(argv[a], "rb");
        if (!f) { perror(argv[a]); return 1; }
        fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f);
        uint8_t *in = malloc(n + 1), *out = malloc(n + 1), *cmp = malloc(n + n / 8 + 1024);
        if (!in || !out || !cmp || fread(in, 1, n, f) != n) return 1;
        fclose(f);
        unsigned c = cfg;
        if (c == 99) for (c = 4; c < 10 && ((size_t)1 << (16 + c)) < n * 4; c++) {}
        if (cfg == 99) c |= model;
        aer_cm *z = aer_cm_new(&heap, c);
        if (!z) { fprintf(stderr, "no model\n"); return 1; }
        static size_t len[65536]; size_t nb = 0, tot = 0;
        double c0, i0, c1, i1; counters(&c0, &i0);
        double t0 = cpu();
        if (budget) {
            for (size_t p = 0; p < n; p += (size_t)1 << 24) aer_cm_probe(z, in, 0, (uint32_t)p, (uint32_t)(p + ((size_t)1 << 24) < n ? p + ((size_t)1 << 24) : n));
            unsigned m;
            int ok = aer_cm_choose(z, (uint64_t)budget * n + startup, &m, &thr);
            aer_cm_model(z, m);
            fprintf(stderr, "%s: model %u threshold %u%s\n", argv[a], m, thr, ok ? "" : " OVER BUDGET");
        }
        aer_cm_threshold(z, thr);
        for (size_t p = 0; p < n; p += (size_t)1 << blog) {
            size_t e = p + ((size_t)1 << blog) < n ? p + ((size_t)1 << blog) : n;
            size_t k = aer_cm_encode(z, in, 0, (uint32_t)p, (uint32_t)e, cmp + tot, (e - p) + (e - p) / 8 + 64);
            if (!k) { fprintf(stderr, "encode failed\n"); return 1; }
            len[nb++] = k; tot += k;
        }
        double t1 = cpu(), t2 = t1; counters(&c1, &i1);
        const char *name = strrchr(argv[a], '/');
        printf("%s %zu %zu", name ? name + 1 : argv[a], n, tot + 8 * nb);
        printf(" ecyc=%.0f eins=%.0f", (c1 - c0) / (double)(n ? n : 1), (i1 - i0) / (double)(n ? n : 1));
        uint64_t nf, nm; aer_cm_counts(z, &nf, &nm);
        printf(" coded=%.4f", (double)nm / (double)(nf + nm ? nf + nm : 1));
        if (!enc_only) {
            aer_cm_reset(z);
            t1 = t1 - t0; t0 = cpu();
            size_t q = 0, b = 0; counters(&c1, &i1);
            for (size_t p = 0; p < n; p += (size_t)1 << blog, b++) {
                size_t e = p + ((size_t)1 << blog) < n ? p + ((size_t)1 << blog) : n;
                if (aer_cm_decode(z, cmp + q, len[b], out, 0, (uint32_t)p, (uint32_t)e) != AER_OK) { printf(" DECODE ERROR\n"); return 1; }
                q += len[b];
            }
            t2 = cpu() - t0; counters(&c0, &i0);
            if (memcmp(in, out, n)) { size_t i = 0; while (in[i] == out[i]) i++; printf(" MISMATCH at %zu\n", i); return 1; }
            printf(" dcyc=%.0f dins=%.0f enc=%.1f dec=%.1f", (c0 - c1) / (double)(n ? n : 1), (i0 - i1) / (double)(n ? n : 1),
                   t1 / (double)(n ? n : 1), t2 / (double)(n ? n : 1));
        }
        printf(" pipc=%.2f", pins / (pcyc + 1));
        printf(" mem=%.1fM\n", (double)aer_cm_memory(c) / 1048576);
        fflush(stdout); aer_cm_free(z); free(in); free(out); free(cmp);
    }
    return 0;
}
