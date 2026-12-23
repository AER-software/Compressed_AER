/* Profiler for the CM block: prof [-r repeats] [-m model] [-t thr] [-q qos] [-c cfg] [-d] file...
   Builds against any cm.c (-DCM_C='"path"'), so two revisions can be compared with one harness.
   Every number is a minimum and a median over repeats, from per-process counters (no root needed).
   -e skips decoding (sizes only). -L prints one line per file: name bytes payload flagged mixed decode-cycles model thr (minimum of the repeats).
   -B f,c0,c1,c2,c3 plans like level 10 (300 cycles per byte + 6e8 per file) with these costs per flagged and mixed byte.
   -q: 0 user-interactive (P-cores), 1 utility, 2 background (E-cores). -d loops on decoding only (for xctrace). */
#ifndef CM_C
#define CM_C "entropy/cm.c"
#endif
#include CM_C
#include <libproc.h>
#include <mach/mach_time.h>
#include <pthread/qos.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "xxhash.h"
void *aer_alloc(const aer_allocator *a, size_t n) { (void)a; return malloc(n); }
void aer_dealloc(const aer_allocator *a, void *p) { (void)a; free(p); }

typedef struct { double cyc, ins, pcyc, ns, flt; } ctr;
static ctr now(void)
{
    struct rusage_info_v6 r;
    proc_pid_rusage(getpid(), RUSAGE_INFO_V6, (rusage_info_t *)&r);
    static double tick;
    if (tick == 0) { mach_timebase_info_data_t tb; mach_timebase_info(&tb); tick = (double)tb.numer / tb.denom; }
    return (ctr){(double)r.ri_cycles, (double)r.ri_instructions, (double)r.ri_pcycles,
                 (double)(r.ri_user_time + r.ri_system_time) * tick, (double)r.ri_pageins};
}
static ctr since(ctr a)
{
    ctr b = now();
    return (ctr){b.cyc - a.cyc, b.ins - a.ins, b.pcyc - a.pcyc, b.ns - a.ns, b.flt - a.flt};
}
static int by(const void *a, const void *b) { double x = ((const ctr *)a)->cyc, y = ((const ctr *)b)->cyc; return (x > y) - (x < y); }
static void show(const char *what, ctr *c, int r, double n)
{
    qsort(c, (size_t)r, sizeof *c, by);
    ctr m = c[0], h = c[r / 2];
    printf("  %-8s cyc min %.1f med %.1f max %.1f | ins %.1f ipc %.2f | ns %.2f GHz %.2f P %.0f%%\n", what, m.cyc / n, h.cyc / n,
           c[r - 1].cyc / n, m.ins / n, m.ins / m.cyc, m.ns / n, m.cyc / m.ns, 100 * m.pcyc / m.cyc);
}
/* aer_cm_choose with costs from the command line */
static void choose(const aer_cm_tally *y, double cycles, const double *cost, unsigned *model, unsigned *thr)
{
    double n = (double)(y->flagged + y->mixed);
    for (int i = 0; i < 256; i++) n += (double)y->hist[i];
    *model = *thr = 0;
    for (int least = 160; least >= 0; least -= 160) for (int m = 3; m >= 0; m--) {
        double mixed = (double)y->mixed; int best = -1;
        for (int i = 0; i <= 250; i++) {
            if (mixed * cost[1 + m] + (n - mixed) * cost[0] <= cycles) best = i;
            mixed += (double)y->hist[i];
        }
        if (cost[1 + m] > 0 && best >= least) { *model = (unsigned)m; *thr = (unsigned)best; return; }
    }
}
int main(int argc, char **argv)
{
    int line = 0, enc = 0; double cost[5] = {0};
    int rep = 3, qos = 0, loop = 0, a = 1;
    unsigned model = 1, thr = 242, cfg = 99;
    for (; a < argc && argv[a][0] == '-'; a++) switch (argv[a][1]) {
        case 'r': rep = atoi(argv[++a]); break;
        case 'm': model = (unsigned)atoi(argv[++a]); break;
        case 't': thr = (unsigned)atoi(argv[++a]); break;
        case 'q': qos = atoi(argv[++a]); break;
        case 'c': cfg = (unsigned)atoi(argv[++a]); break;
        case 'd': loop = 1; break;
        case 'L': line = 1; break;
        case 'e': enc = 1; break;
        case 'B': sscanf(argv[++a], "%lf,%lf,%lf,%lf,%lf", cost, cost + 1, cost + 2, cost + 3, cost + 4); break;
        default: return 2;
    }
    const qos_class_t qc[3] = {QOS_CLASS_USER_INTERACTIVE, QOS_CLASS_UTILITY, QOS_CLASS_BACKGROUND};
    pthread_set_qos_class_self_np(qc[qos % 3], 0);
    static ctr ce[64], cd[64], cn[64], cr[64];
    if (rep > 64) rep = 64;
    const aer_allocator heap = {0};
    double Tf = 0, Tm = 0, Tc = 0; uint64_t Tb = 0, Tn = 0; XXH64_state_t H; XXH64_reset(&H, 0);
    for (; a < argc; a++) {
        FILE *f = fopen(argv[a], "rb");
        if (!f) { perror(argv[a]); return 1; }
        fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f);
        uint8_t *in = malloc(n + 1), *out = calloc(n + 1, 1), *cmp = malloc(n + n / 8 + 1024);
        if (!in || !out || !cmp || fread(in, 1, n, f) != n) return 1;
        fclose(f);
        const unsigned sc = cfg == 99 ? aer_cm_size_code(n) : cfg;
        if (cost[0] > 0) {
            aer_cm *z = aer_cm_new(&heap, sc);
            aer_cm_tally y = {0};
            aer_cm_probe(z, in, 0, 0, (uint32_t)n, &y);
            choose(&y, 300 * (double)n + 6e8, cost, &model, &thr);
            aer_cm_free(z);
        }
        const unsigned c = sc | model << 4;
        const char *name = strrchr(argv[a], '/'); name = name ? name + 1 : argv[a];
        size_t k = 0; uint64_t nf = 0, nm = 0;
        for (int i = 0; i < rep; i++) {
            ctr t = now(); aer_cm *z = aer_cm_new(&heap, c); cn[i] = since(t);
            t = now(); aer_cm_reset(z); cr[i] = since(t);
            aer_cm_threshold(z, thr);
            t = now(); k = aer_cm_encode(z, in, 0, 0, (uint32_t)n, cmp, n + n / 8 + 1024); ce[i] = since(t);
            aer_cm_counts(z, &nf, &nm);
            if (!enc) do {
                aer_cm_reset(z);
                t = now(); aer_status st = aer_cm_decode(z, cmp, k, out, 0, 0, (uint32_t)n); cd[i] = since(t);
                if (st != AER_OK || memcmp(in, out, n)) { printf("%s DECODE ERROR\n", name); return 1; }
            } while (loop);
            aer_cm_free(z);
        }
        if (line) {
            qsort(cd, (size_t)rep, sizeof *cd, by);
            printf("%s %zu %zu %llu %llu %.0f %u %u\n", name, n, k, (unsigned long long)nf, (unsigned long long)nm, cd[0].cyc, model, thr);
            fflush(stdout); free(in); free(out); free(cmp); continue;
        }
        printf("%s %zu -> %zu m%u t%u mixed %.4f hash %016llx\n", name, n, k, model, thr, (double)nm / (double)n,
               (unsigned long long)XXH64(cmp, k, 0));
        XXH64_update(&H, cmp, k);
        if (a == 1 || rep > 1) { show("new", cn, rep, 1e6); show("reset", cr, rep, 1e6); }
        show("encode", ce, rep, (double)n); show("decode", cd, rep, (double)n);
        printf("  decode cycles per mixed byte, flagged byte at 60: %.0f (ins at 230: %.0f)\n",
               nm ? (cd[0].cyc - 60. * (double)nf) / (double)nm : 0, nm ? (cd[0].ins - 230. * (double)nf) / (double)nm : 0);
        Tf += (double)nf; Tm += (double)nm; Tc += cd[0].cyc; Tb += k; Tn += n;
        free(in); free(out); free(cmp);
    }
    if (!line) printf("TOTAL %llu -> %llu decode %.1f cyc/B, %.0f per mixed byte, hash %016llx\n", (unsigned long long)Tn, (unsigned long long)Tb,
           Tc / (double)Tn, (Tc - 60 * Tf) / Tm, (unsigned long long)XXH64_digest(&H));
    return 0;
}
