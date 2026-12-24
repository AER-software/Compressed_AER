/* R07: size and speed of src/lza on the sequences of level 9 frames. usage: lzabench THREADS FILE.aer RAW ... (sequences via lzcost.c's hook) */
#define main lzcost_main
#include "lzcost.c"
#undef main
#include "lza/lza.h"
#include <pthread.h>
#ifndef CPUCLK
#define CPUCLK CLOCK_MONOTONIC
#endif
#include <stdatomic.h>
#include <time.h>
static double now(void) { struct timespec t; clock_gettime(CPUCLK, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
typedef struct { lza_tokens t; uint8_t *z; size_t n; uint32_t s, raw; } Blk; static Blk *bk; static uint32_t nb; static atomic_uint job; static atomic_int bad;
static void *dec(void *a) { (void)a; void *m = malloc(lza_model_size()); lza_seq *q = malloc((LZA_MAX_RAW / 2 + 1) * sizeof *q); uint8_t *l = malloc(LZA_MAX_RAW + 1), *cl = malloc(LZA_MAX_RAW * 2), *inf = malloc(LZA_MAX_RAW + 1);
    for (uint32_t i; (i = atomic_fetch_add(&job, 1)) < nb;) { Blk *b = &bk[i]; lza_tokens t = {.seq = q, .lit = l, .cls = cl, .info = inf}; if (!b->n) continue; if (lza_read(&t, b->s, b->raw, m, b->z, b->n) || t.nseq != b->t.nseq || memcmp(t.seq, b->t.seq, t.nseq * sizeof *q) || memcmp(t.lit, b->t.lit, t.nlit)) atomic_store(&bad, 1); } free(m); free(q); free(l); return NULL; }
int main(int ac, char **av) { int th = atoi(av[1]); uint64_t tn = 0, tz = 0; double td = 0, tc = 0, te = 0; void *m = malloc(lza_model_size()); nib_rec *rec = malloc(LZA_RECS(LZA_MAX_RAW) * sizeof *rec);
    for (int a = 2; a + 1 < ac; a += 2) { FILE *f = fopen(av[a], "rb"); fseek(f, 0, SEEK_END); size_t zn = (size_t)ftell(f); rewind(f); uint8_t *z = malloc(zn + 8); if (fread(z, 1, zn, f) != zn) return 1; fclose(f); f = fopen(av[a + 1], "rb"); fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f); uint8_t *x = malloc(n + 64), *o = malloc(n + 64); if (fread(x, 1, n, f) != n) return 1; fclose(f);
        aer_frame_info fi; aer_block_info b; ns = 0; pend = 0; if (aer_read_frame_info(z, zn, &fi)) return 1; size_t at = fi.header_size; uint32_t p = 0;
        do { if (aer_read_block_info(z + at, zn - at, &b)) return 1; at += b.header_size; if (b.type == 2) { if (x_lz_decode(z + at, b.payload_len, o, 0, p, p + b.raw_len)) return 1; } else { if (b.type == 1) { uint32_t r[3] = {1, 4, 8}; hook(p, 1, b.raw_len - 1, r, 0); } memcpy(o + p, x + p, b.raw_len); } p += b.raw_len; at += b.payload_len; } while (!b.last);
        nb = (uint32_t)((n + LZA_MAX_RAW - 1) / LZA_MAX_RAW); bk = calloc(nb, sizeof *bk); size_t si = 0, tot = 0;
        for (uint32_t i = 0; i < nb; i++) { uint32_t s = i * LZA_MAX_RAW, e = s + LZA_MAX_RAW < n ? s + LZA_MAX_RAW : (uint32_t)n; Blk *B = &bk[i]; B->s = s; B->raw = e - s; B->t.seq = malloc((B->raw / 2 + 1) * sizeof(lza_seq)); B->z = malloc(B->raw + 64); size_t best = 0;
            for (int sub = 0; sub < 2; sub++) { lza_tokens t = {.seq = sub ? malloc((B->raw / 2 + 1) * sizeof(lza_seq)) : B->t.seq, .lit = malloc(B->raw + 1), .cls = malloc(B->raw * 2 + 8), .info = malloc(B->raw + 1), .sub = sub}; uint32_t q = s, ls = s, d = 1; size_t j = si;
                while (j < ns && q < e) { Seq w = sq[j]; uint32_t ms = w.pos + w.ll, me = ms + w.ml; if (ms < q) ms = q; if (me > e) me = e; if (ms >= e) break; if (me >= ms + 2) { t.seq[t.nseq++] = (lza_seq){ms - ls, me - ms, w.d}; for (uint32_t y = ls; y < ms; y++) t.lit[t.nlit++] = (uint8_t)(x[y] - (sub && y >= d ? x[y - d] : 0)); d = w.d; ls = q = me; } if (w.pos + w.ll + w.ml > e) break; j++; }
                for (uint32_t y = ls; y < e; y++) t.lit[t.nlit++] = (uint8_t)(x[y] - (sub && y >= d ? x[y - d] : 0));
                uint8_t *w = malloc(B->raw + 64); double c = now(); size_t k = lza_write(&t, s, B->raw, m, rec, w, B->raw); te += now() - c; if (k && (!best || k < best)) { best = k; memcpy(B->z, w, k); B->n = k; B->t = t; } free(w); if (sub) si = j; }
            tot += best ? best : B->raw; }
        double v[5]; for (int r = 0; r < 5; r++) { job = 0; pthread_t id[16]; double c = now(); if (th == 1) dec(NULL); else { for (int i = 0; i < th; i++) pthread_create(&id[i], NULL, dec, NULL); for (int i = 0; i < th; i++) pthread_join(id[i], NULL); } v[r] = now() - c; } double best = v[0]; for (int i = 0; i < 5; i++) for (int j = i + 1; j < 5; j++) if (v[j] < v[i]) { double y = v[i]; v[i] = v[j]; v[j] = y; } best = v[2];
        double c = now(); memset(o, 0, n); c = now(); for (uint32_t i = 0; i < nb; i++) if (bk[i].n) { if (lza_copy(&bk[i].t, o, 0, bk[i].s, bk[i].raw)) atomic_store(&bad, 1); } else memcpy(o + bk[i].s, x + bk[i].s, bk[i].raw); c = now() - c; if (memcmp(o, x, n)) atomic_store(&bad, 1);
        if (n > 5000000) printf("%s %zu -> %zu tokens %.0f MB/s copy %.0f MB/s%s\n", strrchr(av[a + 1], '/') + 1, n, tot, n / best / 1e6, n / c / 1e6, bad ? " BAD" : ""); fflush(stdout); tn += n; tz += tot; td += best; tc += c; free(z); free(x); free(o); }
    printf("TOTAL %llu -> %llu; tokens %.0f MB/s, copy %.0f MB/s, write %.0f MB/s%s\n", (unsigned long long)tn, (unsigned long long)tz, tn / td / 1e6, tn / tc / 1e6, tn * 2 / te / 1e6, bad ? " BAD" : ""); return bad; }
