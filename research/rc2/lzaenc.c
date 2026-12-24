/* R09 to R36: size and time of the parallel LZA encoder. usage: lzaenc THREADS NEAR FAR PASSES FILE... Every block is decoded and compared.
   One index per 64 MiB, as in src/pack.c. Before R36 the index was chains of hashes over 7 bytes; see the history of this file. */
#include "lza/parse.h"
#include "par.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
enum { R = LZA_MAX_RAW, CHUNK = 1 << 26 };
static double now(int cpu) { struct timespec t; clock_gettime(cpu ? CLOCK_PROCESS_CPUTIME_ID : CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void *get(void *o, size_t n) { (void)o; return malloc(n); }
static void put(void *o, void *p) { (void)o; free(p); }
static const aer_allocator heap = {get, put, NULL};
static lza_index z;
static unsigned near, far, passes;
static uint8_t *out;
static size_t size[CHUNK / R];
static struct { struct lza_parser *p; void *m; nib_rec *rec; lza_tokens t; } c[PAR_MAX];
static void job(void *v, unsigned j, unsigned w) {
    uint32_t s = j * R, raw = z.n - s < R ? z.n - s : R;
    (void)v;
    if (!c[w].p) {
        c[w].p = lza_parser_init(malloc(lza_parser_memory(R)), R);
        c[w].m = malloc(lza_model_size());
        c[w].rec = malloc(LZA_RECS(R) * sizeof(nib_rec));
        c[w].t = (lza_tokens){.seq = malloc((R / 2 + 1) * sizeof(lza_seq)), .lit = malloc(R + 1), .cls = malloc(2 * R), .info = malloc(R + 1)};
    }
    lza_parse(c[w].p, &z, s, raw, near, far, passes, &c[w].t);
    size[j] = lza_write(&c[w].t, s, raw, c[w].m, c[w].rec, out + s, raw);
}
int main(int ac, char **av) {
    int threads = atoi(av[1]);
    near = (unsigned)atoi(av[2]), far = (unsigned)atoi(av[3]), passes = (unsigned)atoi(av[4]);
    lza_parse_init();
    uint8_t *x = malloc(CHUNK), *o = malloc(CHUNK + 1);
    out = malloc(CHUNK);
    double wall[2] = {0}, cpu[2] = {0};
    unsigned long long raw_all = 0, all = 0;
    for (int a = 5; a < ac; a++) {
        FILE *f = fopen(av[a], "rb");
        size_t n, raw = 0, sum = 0;
        double wi = 0;
        if (!f) return 2;
        while ((n = fread(x, 1, CHUNK, f)) > 0) {
            double w = now(0), k = now(1);
            if (!lza_index_new(&z, &heap, threads, x, (uint32_t)n)) return 2;
            wall[0] += now(0) - w, wi += now(0) - w, cpu[0] += now(1) - k;
            w = now(0), k = now(1);
            unsigned blocks = (unsigned)((n + R - 1) / R);
            par_for(threads, blocks, job, NULL);
            wall[1] += now(0) - w, cpu[1] += now(1) - k;
            for (unsigned j = 0; j < blocks; j++) {
                uint32_t s = j * R, part = (uint32_t)n - s < R ? (uint32_t)n - s : R;
                sum += size[j] ? size[j] : part;
                if (!size[j]) memcpy(o + s, x + s, part);
                else if (lza_read(&c[0].t, s, part, c[0].m, out + s, size[j]) || lza_copy(&c[0].t, o, 0, s, part)) { puts("BAD"); return 1; }
            }
            if (memcmp(o, x, n)) { puts("BAD"); return 1; }
            lza_index_free(&z, &heap);
            raw += n;
        }
        fclose(f);
        printf("%s %zu -> %zu  index %.1f ns/B\n", strrchr(av[a], '/') + 1, raw, sum, wi * 1e9 / (double)raw);
        fflush(stdout);
        raw_all += raw, all += sum;
    }
    printf("TOTAL %llu -> %llu; index %.2f s (CPU %.1f), blocks %.2f s (CPU %.1f)\n", raw_all, all, wall[0], cpu[0], wall[1], cpu[1]);
    return 0;
}
