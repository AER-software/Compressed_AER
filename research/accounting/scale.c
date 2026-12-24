/* Process scaling and heap use (sections 1.5, 4.8, 6). C17, POSIX.
   scale AERC LEVEL FILE MAXP    P = 1.. copies of pack, then of unpack, at once; median wall time of 3 rounds, MiB/s of content together
   scale heap LEVEL FILE         allocator calls and peak heap of the streaming encoder and decoder, 64 KiB calls */
#include "aer.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static void die(const char *s) { fprintf(stderr, "scale: %s\n", s); exit(1); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static double round_of(int p, const char *exe, const char *cmd, const char *lev, const char *in) {
    double t = now(); for (int i = 0; i < p; i++) { pid_t k = fork(); if (k < 0) die("fork"); if (!k) { int f = open(in, O_RDONLY), o = open("/dev/null", O_WRONLY); dup2(f, 0); dup2(o, 1); if (*cmd == 'p') execl(exe, exe, cmd, "-L", lev, (char *)0); else execl(exe, exe, cmd, (char *)0); _exit(127); } }
    for (int i = 0, st; i < p; i++) if (wait(&st) < 0 || st) die("child failed");
    return now() - t;
}
static size_t live, peak; static long calls;
static void *al(void *o, size_t n) { (void)o; size_t *p = malloc(n + 16); if (!p) return NULL; *p = n; live += n; if (live > peak) peak = live; calls++; return p + 2; }
static void fr(void *o, void *p) { (void)o; if (p) { size_t *q = (size_t *)p - 2; live -= *q; free(q); } }
static void heap(const char *lev, const char *path) {
    FILE *f = fopen(path, "rb"); if (!f || fseek(f, 0, SEEK_END)) die(path); size_t n = (size_t)ftell(f), z = 0, cap; rewind(f); uint8_t *in = malloc(n + 1), *out = malloc(cap = aer_compress_bound(n)), *b = malloc(65536); if (!in || !out || !b || fread(in, 1, n, f) != n) die("read"); fclose(f);
    aer_params p; aer_params_init(&p); p.level = atoi(lev); p.content_size = n; p.allocator = (aer_allocator){al, fr, NULL}; aer_enc *e; if (aer_enc_new(&e, &p)) die("encoder"); size_t c, g; aer_status s;
    for (size_t i = 0; i < n; i += c) { s = aer_enc_update(e, in + i, n - i < 65536 ? n - i : 65536, &c, out + z, cap - z, &g); if (s < 0) die(aer_strerror(s)); z += g; }
    do { s = aer_enc_finish(e, out + z, cap - z, &g); z += g; } while (s == AER_MORE); if (s) die(aer_strerror(s)); aer_enc_free(e); if (live) die("leak");
    printf("%s,%zu,%zu,%ld,%.1f,", lev, n, z, calls, (double)peak / 1048576); calls = 0; peak = 0;
    aer_limits l; aer_limits_init(&l); l.allocator = p.allocator; aer_dec *d; if (aer_dec_new(&d, &l)) die("decoder"); size_t done = 0; s = AER_MORE;
    for (size_t i = 0; s == AER_MORE; i += c) { s = aer_dec_update(d, out + i, z - i < 65536 ? z - i : 65536, &c, b, 65536, &g); if (s < 0 || memcmp(b, in + done, g)) die("decode"); done += g; }
    if (done != n) die("length"); aer_dec_free(d); if (live) die("leak"); printf("%ld,%.1f\n", calls, (double)peak / 1048576);
}
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
int main(int ac, char **a) {
    if (ac == 4 && !strcmp(a[1], "heap")) { heap(a[2], a[3]); return 0; }
    if (ac != 5) { fputs("usage: see scale.c\n", stderr); return 2; }
    char t[] = "/tmp/aer-scale-XXXXXX"; int k = mkstemp(t); if (k < 0) die("temp"); pid_t c = fork(); if (!c) { int f = open(a[3], O_RDONLY); dup2(f, 0); dup2(k, 1); execl(a[1], a[1], "pack", "-L", a[2], (char *)0); _exit(127); }
    int st; if (waitpid(c, &st, 0) < 0 || st) die("pack"); close(k); FILE *f = fopen(a[3], "rb"); if (!f || fseek(f, 0, SEEK_END)) die(a[3]); double mib = (double)ftell(f) / 1048576; fclose(f);
    puts("level,direction,processes,wall_s,MiB_per_s,speedup");
    for (int d = 0; d < 2; d++) { double one = 0; for (int p = 1; p <= atoi(a[4]); p++) { double w[3]; for (int r = 0; r < 3; r++) w[r] = round_of(p, a[1], d ? "unpack" : "pack", a[2], d ? t : a[3]); qsort(w, 3, sizeof *w, cmpd); double v = p * mib / w[1]; if (p == 1) one = v; printf("%s,%s,%d,%.2f,%.1f,%.2f\n", a[2], d ? "unpack" : "pack", p, w[1], v, v / one); fflush(stdout); } }
    unlink(t); return 0;
}
