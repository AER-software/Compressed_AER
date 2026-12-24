/* R23: over all choices of files that keep BWT blocks, the least extra decode time that still passes C1, and the least size within gzip's decode time.
   usage: frontier LIMIT_BYTES sessions/s1.csv sessions/s2.csv    (s1: level 12 with BWT blocks, s2: LZA only; both with gzip -6 beside it) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { F = 64, RUNS = 9 };
static struct { char name[40]; long z[2]; double t[2][RUNS], g[RUNS]; int n[2], ng; } f[F];
static int cmp(const void *a, const void *b) { double d = *(const double *)a - *(const double *)b; return (d > 0) - (d < 0); }
static double median(double *v, int n) { qsort(v, (size_t)n, sizeof *v, cmp); return n ? v[n / 2] : 0; }
int main(int argc, char **argv) {
    int n = 0;
    char line[600];
    if (argc != 4) return 2;
    for (int s = 0; s < 2; s++) {
        FILE *in = fopen(argv[2 + s], "r");
        if (!in) return 2;
        while (fgets(line, sizeof line, in)) {
            char *c[18], *p = line;
            int k = 0, i = 0;
            for (; k < 18 && p; k++) { c[k] = p; p = strchr(p, ','); if (p) *p++ = 0; }
            if (k < 17 || !strcmp(c[0], "codec")) continue;
            while (i < n && strcmp(f[i].name, c[2])) i++;
            if (i == n) { if (n == F) return 2; snprintf(f[n++].name, sizeof f[0].name, "%s", c[2]); }
            if (!strcmp(c[0], "gzip-6")) { if (!s && f[i].ng < RUNS) f[i].g[f[i].ng++] = atof(c[12]); }
            else if (f[i].n[s] < RUNS) f[i].t[s][f[i].n[s]++] = atof(c[12]), f[i].z[s] = atol(c[7]);
        }
        fclose(in);
    }
    long all = 0, save[F];
    double gzip = 0, lza = 0, cost[F];
    int m = 0;
    for (int i = 0; i < n; i++) {
        double a = median(f[i].t[0], f[i].n[0]), b = median(f[i].t[1], f[i].n[1]);
        all += f[i].z[1]; gzip += median(f[i].g, f[i].ng); lza += b;
        if (f[i].z[1] - f[i].z[0] > 1000) { save[m] = f[i].z[1] - f[i].z[0]; cost[m++] = a > b ? a - b : 0; }
    }
    long need = all - atol(argv[1]) + 1, best = all;
    double least = 1e9;
    for (unsigned set = 0; set < 1u << m; set++) {
        long s = 0; double t = 0;
        for (int i = 0; i < m; i++) if (set >> i & 1) s += save[i], t += cost[i];
        if (s >= need && t < least) least = t;
        if (t <= gzip && all - s < best) best = all - s;
    }
    printf("LZA only: %ld bytes, %.3f s; gzip -6: %.3f s\nleast extra time for BWT blocks that passes C1: %.3f s\nleast size if only BWT blocks took time and had gzip's: %ld bytes\n", all, lza, gzip, least, best);
    return 0;
}
