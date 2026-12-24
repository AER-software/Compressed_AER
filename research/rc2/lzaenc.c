/* R09: size and speed of the parallel LZA encoder. usage: lzaenc THREADS DEPTH PASSES FILE... Every block is decoded and compared. */
#include "lza/parse.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static int T, depth, passes; static lza_index z; static uint32_t nb, *fst[16], *lst[16]; static uint8_t *out; static size_t *zl; static atomic_uint job;
static void *idx(void *a) { int t = (int)(size_t)a; lza_index_range(&z, (uint32_t)((uint64_t)z.n * t / T), (uint32_t)((uint64_t)z.n * (t + 1) / T), fst[t], lst[t]); return NULL; }
static void *enc(void *a) { (void)a; enum { R = LZA_MAX_RAW }; struct lza_parser *p = lza_parser_init(malloc(lza_parser_memory(R)), R); void *m = malloc(lza_model_size()); nib_rec *rec = malloc(LZA_RECS(R) * sizeof *rec);
    lza_tokens t = {.seq = malloc((R / 2 + 1) * sizeof(lza_seq)), .lit = malloc(R + 1), .cls = malloc(2 * R), .info = malloc(R + 1)};
    for (uint32_t i; (i = atomic_fetch_add(&job, 1)) < nb;) { uint32_t s = i * R, raw = z.n - s < R ? z.n - s : R; lza_parse(p, &z, s, raw, depth, passes, &t); zl[i] = lza_write(&t, s, raw, m, rec, out + s, raw); } return NULL; }
int main(int ac, char **av) { T = atoi(av[1]); depth = atoi(av[2]); passes = atoi(av[3]); lza_parse_init(); double ti = 0, te = 0; uint64_t tn = 0, tz = 0; pthread_t id[16];
    for (int a = 4; a < ac; a++) { FILE *f = fopen(av[a], "rb"); fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f); uint8_t *x = malloc(n + 8); if (fread(x, 1, n, f) != n) return 1; fclose(f); double c = now();
        unsigned log = 14; while (log < 20 && (1u << log) < n / 4) log++; z = (lza_index){x, (uint32_t)n, log, malloc(n * 4 + 4), malloc(n * 4 + 4)}; size_t hs = (size_t)8 << log; uint32_t *head = malloc(hs); memset(head, 255, hs);
        for (int t = 0; t < T; t++) { fst[t] = malloc(hs); lst[t] = malloc(hs); pthread_create(&id[t], NULL, idx, (void *)(size_t)t); } for (int t = 0; t < T; t++) { pthread_join(id[t], NULL); lza_index_join(&z, head, fst[t], lst[t]); free(fst[t]); free(lst[t]); } free(head);
        double d = now(); ti += d - c; nb = (uint32_t)((n + LZA_MAX_RAW - 1) / LZA_MAX_RAW); out = malloc(n); zl = calloc(nb, sizeof *zl); job = 0; for (int t = 0; t < T; t++) pthread_create(&id[t], NULL, enc, NULL); for (int t = 0; t < T; t++) pthread_join(id[t], NULL); double e = now(); te += e - d;
        size_t tot = 0; uint8_t *o = malloc(n + 1); void *m = malloc(lza_model_size()); lza_tokens t = {.seq = malloc((LZA_MAX_RAW / 2 + 1) * sizeof(lza_seq)), .lit = malloc(LZA_MAX_RAW + 1), .cls = malloc(2 * LZA_MAX_RAW), .info = malloc(LZA_MAX_RAW + 1)};
        for (uint32_t i = 0; i < nb; i++) { uint32_t s = i * LZA_MAX_RAW, raw = (uint32_t)n - s < LZA_MAX_RAW ? (uint32_t)n - s : LZA_MAX_RAW; tot += zl[i] ? zl[i] : raw; if (!zl[i]) { memcpy(o + s, x + s, raw); continue; } if (lza_read(&t, s, raw, m, out + s, zl[i]) || lza_copy(&t, o, 0, s, raw)) { printf("BAD block %u\n", i); return 1; } } if (memcmp(o, x, n)) { puts("MISMATCH"); return 1; }
        if (n > 5000000) printf("%s %zu -> %zu  %.1f MB/s\n", strrchr(av[a], '/') + 1, n, tot, n / (e - c) / 1e6); fflush(stdout); tn += n; tz += tot; free(x); free(o); free(out); free(zl); free(z.near); free(z.far); }
    printf("TOTAL %llu -> %llu; index %.2f s, blocks %.2f s, %.1f MB/s\n", (unsigned long long)tn, (unsigned long long)tz, ti, te, tn / (ti + te) / 1e6); return 0; }
