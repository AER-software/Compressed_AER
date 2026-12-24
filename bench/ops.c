/* Operational metrics for bench/OPERATIONS.md. C17, POSIX, links libaer.a.
   ops first ROUNDS IN CMD...       run a decoder that reads IN on stdin and writes stdout. Prints CSV:
                                    median first-byte wall s, median total wall s, median CPU s, bytes
   ops model < rows                 rows "name bytes decode_s": serial restore time at 1/10/100/1000 Mbit/s, pairwise break-even bandwidth
   ops index FILE.aer               one line "raw compressed" per independently decodable run of blocks
   ops slice FILE.aer RAWFILE N     decode N seeded random runs alone, as frames of their own, and compare with RAWFILE
   ops memory LEVEL ROUNDS FILE   one shot in memory, without process start and I/O. Prints CSV: frame bytes, block payload bytes, median CPU s
                                    to encode and to decode; compares the output
   ops access READ N < index        N seeded random reads of READ bytes: mean compressed bytes read and bytes decoded per byte wanted */
#include "aer.h"
#define XXH_INLINE_ALL
#include "xxhash.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void die(const char *m) { fprintf(stderr, "ops: %s\n", m); exit(2); }
static uint64_t seed = 20261223;
static uint64_t rnd(void) { /* splitmix64 */
    uint64_t z = (seed += UINT64_C(0x9E3779B97F4A7C15));
    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9); z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static int dcmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f || fseek(f, 0, SEEK_END)) die(p);
    long s = ftell(f); rewind(f); uint8_t *b = malloc((size_t)s + 1);
    if (!b || fread(b, 1, (size_t)s, f) != (size_t)s) die(p);
    fclose(f); *n = (size_t)s; return b;
}
static int first(int rounds, const char *in, char **cmd) {
    double a[99], b[99], c[99]; long long bytes = 0; static char buf[1 << 16];
    if (rounds < 1 || rounds > 99) die("rounds 1..99");
    for (int r = 0; r < rounds; r++) {
        int fd[2]; if (pipe(fd)) die("pipe");
        double t0 = now(), t1 = 0; pid_t p = fork(); if (p < 0) die("fork");
        if (!p) { int i = open(in, O_RDONLY); if (i < 0 || dup2(i, 0) < 0 || dup2(fd[1], 1) < 0) _exit(126); close(fd[0]); close(fd[1]); execvp(cmd[0], cmd); _exit(127); }
        close(fd[1]); bytes = 0;
        for (ssize_t k; (k = read(fd[0], buf, sizeof buf)) != 0;) { if (k < 0) { if (errno == EINTR) continue; die("read"); } if (!bytes) t1 = now(); bytes += k; }
        close(fd[0]); int st; struct rusage u;
        if (wait4(p, &st, 0, &u) < 0 || !WIFEXITED(st) || WEXITSTATUS(st)) die("decoder failed");
        b[r] = now() - t0; a[r] = bytes ? t1 - t0 : b[r];
        c[r] = (double)(u.ru_utime.tv_sec + u.ru_stime.tv_sec) + (double)(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6;
    }
    qsort(a, (size_t)rounds, sizeof *a, dcmp); qsort(b, (size_t)rounds, sizeof *b, dcmp); qsort(c, (size_t)rounds, sizeof *c, dcmp);
    printf("%.4f,%.4f,%.4f,%lld\n", a[rounds / 2], b[rounds / 2], c[rounds / 2], bytes);
    return 0;
}
static int model(void) {
    char name[64][64]; double z[64], d[64]; int n = 0; const double bw[] = {1, 10, 100, 1000};
    while (n < 64 && scanf("%63s %lf %lf", name[n], &z[n], &d[n]) == 3) n++;
    if (!n || !feof(stdin)) die("bad rows");
    puts("| codec | bytes | decode s | 1 Mbit/s | 10 Mbit/s | 100 Mbit/s | 1000 Mbit/s |\n|---|--:|--:|--:|--:|--:|--:|");
    for (int i = 0; i < n; i++) {
        printf("| %s | %.0f | %.2f", name[i], z[i], d[i]);
        for (int k = 0; k < 4; k++) printf(" | %.2f", d[i] + 8 * z[i] / (bw[k] * 1e6));
        puts(" |");
    }
    puts("\nBreak-even Mbit/s: the row's codec restores faster than the column's below this bandwidth.\n");
    printf("| denser \\ faster"); for (int j = 0; j < n; j++) printf(" | %s", name[j]);
    printf(" |\n|---"); for (int j = 0; j < n; j++) printf("|--:"); puts("|");
    for (int i = 0; i < n; i++) {
        printf("| %s", name[i]);
        for (int j = 0; j < n; j++) {
            if (z[i] >= z[j]) printf(" | ");                               /* not denser */
            else if (d[i] <= d[j]) printf(" | always");
            else printf(" | %.1f", 8 * (z[j] - z[i]) / (d[i] - d[j]) / 1e6);
        }
        puts(" |");
    }
    return 0;
}
typedef struct { size_t at, z, raw_at, raw, last; } Run; /* last: offset of the last block's tag */
static Run *runs(const uint8_t *f, size_t n, size_t *count, aer_frame_info *fi) {
    size_t cap = 64, k = 0, raw = 0; Run *r = malloc(cap * sizeof *r); aer_block_info b;
    if (!r || aer_read_frame_info(f, n, fi)) die("not an aer file");
    size_t at = fi->header_size;
    do {
        if (aer_read_block_info(f + at, n - at, &b)) die("bad block");
        size_t len = b.header_size + b.payload_len; if (len > n - at) die("truncated");
        if (b.reset) { if (k == cap && !(r = realloc(r, (cap *= 2) * sizeof *r))) die("memory"); r[k++] = (Run){at, 0, raw, 0, at}; }
        if (!k) die("no reset");
        r[k - 1].z += len; r[k - 1].raw += b.raw_len; r[k - 1].last = at; raw += b.raw_len; at += len;
    } while (!b.last);
    *count = k; return r;
}
static int slice(const char *aer, const char *rawf, int n) {
    size_t fn, rn, k; uint8_t *f = slurp(aer, &fn), *x = slurp(rawf, &rn); aer_frame_info fi; Run *r = runs(f, fn, &k, &fi);
    for (int i = 0; i < n; i++) {
        Run q = r[rnd() % k]; uint8_t *g = malloc(q.z + 7), *o = malloc(q.raw + 1); size_t got = 0, used = 0; aer_limits l;
        if (!g || !o || q.raw_at + q.raw > rn) die("slice");
        memcpy(g, f, 4); g[4] = 0; g[5] = f[5]; g[6] = (uint8_t)XXH64(g, 6, 0);
        memcpy(g + 7, f + q.at, q.z); g[7 + q.last - q.at] |= 0x80;
        aer_limits_init(&l);
        aer_status s = aer_decode(o, q.raw, &got, g, q.z + 7, &used, &l);
        if (s || got != q.raw || used != q.z + 7 || memcmp(o, x + q.raw_at, got)) { fprintf(stderr, "ops: run at %zu: %s\n", q.at, aer_strerror(s)); return 1; }
        free(g); free(o);
    }
    printf("%d of %zu runs decoded alone, identical\n", n, k); free(r); free(f); free(x); return 0;
}
static int access_cost(double want, int n) {
    size_t cap = 1024, k = 0; double (*g)[2] = malloc(cap * sizeof *g), total = 0, z = 0, rd = 0, dec = 0;
    while (g && scanf("%lf %lf", &g[k][0], &g[k][1]) == 2) { total += g[k][0]; z += g[k][1]; if (++k == cap) g = realloc(g, (cap *= 2) * sizeof *g); }
    if (!g || !k || total < want || want < 1 || n < 1) die("bad index");
    for (int i = 0; i < n; i++) {
        double a = (double)(rnd() % (uint64_t)(total - want + 1)), e = a + want, at = 0;
        for (size_t j = 0; j < k && at < e; at += g[j++][0]) if (at + g[j][0] > a) { rd += g[j][1]; dec += (e < at + g[j][0] ? e : at + g[j][0]) - at; }
    }
    printf("%zu,%.0f,%.0f,%.1f,%.1f\n", k, total, z, rd / n / want, dec / n / want); free(g); return 0;
}
static double cpu(void) { struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static int memory(int level, int rounds, const char *path) {
    size_t n, z = 0, got = 0, used, pay = 0; uint8_t *x = slurp(path, &n), *f = malloc(aer_compress_bound(n)), *o = malloc(n + 1); double e[99], d[99];
    aer_params p; aer_limits l; aer_frame_info fi; aer_block_info b; aer_params_init(&p); aer_limits_init(&l); p.level = level; p.content_size = n;
    if (!f || !o || rounds < 1 || rounds > 99) die("memory");
    for (int r = 0; r < rounds; r++) {
        double t = cpu(); if (aer_encode(f, aer_compress_bound(n), &z, x, n, &p)) die("encode"); e[r] = cpu() - t;
        t = cpu(); if (aer_decode(o, n, &got, f, z, &used, &l)) die("decode"); d[r] = cpu() - t;
        if (got != n || used != z || memcmp(o, x, n)) die("mismatch");
    }
    if (aer_read_frame_info(f, z, &fi)) die("frame");
    size_t at = fi.header_size; do { if (aer_read_block_info(f + at, z - at, &b)) die("block"); pay += b.payload_len; at += b.header_size + b.payload_len; } while (!b.last);
    qsort(e, (size_t)rounds, sizeof *e, dcmp); qsort(d, (size_t)rounds, sizeof *d, dcmp);
    printf("%zu,%zu,%zu,%.4f,%.4f\n", n, z, pay, e[rounds / 2], d[rounds / 2]); free(x); free(f); free(o); return 0;
}
int main(int ac, char **av) {
    if (ac > 4 && !strcmp(av[1], "first")) return first(atoi(av[2]), av[3], av + 4);
    if (ac == 2 && !strcmp(av[1], "model")) return model();
    if (ac == 3 && !strcmp(av[1], "index")) { size_t n, k; aer_frame_info fi; uint8_t *f = slurp(av[2], &n); Run *r = runs(f, n, &k, &fi); for (size_t i = 0; i < k; i++) printf("%zu %zu\n", r[i].raw, r[i].z); return 0; }
    if (ac == 5 && !strcmp(av[1], "slice")) return slice(av[2], av[3], atoi(av[4]));
    if (ac == 5 && !strcmp(av[1], "memory")) return memory(atoi(av[2]), atoi(av[3]), av[4]);
    if (ac == 4 && !strcmp(av[1], "access")) return access_cost(atof(av[2]), atoi(av[3]));
    fputs("usage: see ops.c\n", stderr); return 2;
}
