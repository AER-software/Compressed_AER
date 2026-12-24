/* S1: decimal digit residues r = (x - previous) mod 10 under Rice, uncentred (0..9) against centred ([-5,4], zigzag). Test-only C17.
   usage: digits FILE...   lanes as in S0: digit ordinal per line, saturating at 63, history reset per file. Each lane is one Rice stream (J=16). */
#include "rice.h"
#include <stdio.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d %s\n", __LINE__, #c); exit(1); } } while (0)
int main(int ac, char **av) {
    for (int r = 0; r < 10; r++) { int e = r < 5 ? r : r - 10; uint32_t u = zz(e); CHECK(e >= -5 && e <= 4 && u <= 9 && ((unzz(u) + 10) % 10) == r); }
    size_t tot[3] = {0}; puts("file,digits,plain_digit,uncentred,centred");
    for (int a = 1; a < ac; a++) { FILE *f = fopen(av[a], "rb"); CHECK(f && !fseek(f, 0, SEEK_END)); size_t n = (size_t)ftell(f), all = 0, z[3] = {0}; rewind(f); uint8_t *x = malloc(n + 1); CHECK(x && fread(x, 1, n, f) == n); fclose(f);
        uint16_t *v = malloc(2 * n + 2), *y = malloc(2 * n + 2); size_t cap = rice_bound(n, 4, 1); uint8_t *o = malloc(cap); CHECK(v && y && o);
        for (int lane = 0; lane < 64; lane++) for (int k = 0; k < 3; k++) { size_t m = 0; int c = 0, p = 0; for (size_t i = 0; i < n; i++) { if (x[i] == '\n') c = 0; if (x[i] < '0' || x[i] > '9') continue;
                if (c == lane) { int d = x[i] - '0', r = (d + 10 - p) % 10; v[m++] = (uint16_t)(k == 0 ? d : k == 1 ? r : (int)zz(r < 5 ? r : r - 10)); p = d; } if (c < 63) c++; }
            if (!m) break;
            RiceCfg g = {4, P_ZERO, M_BOUND, 1, 1, 0}; size_t b = rice_encode(v, m, &g, o, cap, NULL); CHECK(b && !rice_decode(o, b, y, m) && !memcmp(v, y, 2 * m)); z[k] += b; if (!k) all += m; }
        const char *nm = strrchr(av[a], '/'); printf("%s,%zu,%zu,%zu,%zu\n", nm ? nm + 1 : av[a], all, z[0], z[1], z[2]); for (int k = 0; k < 3; k++) tot[k] += z[k]; free(x); free(v); free(y); free(o); }
    printf("total,,%zu,%zu,%zu\n", tot[0], tot[1], tot[2]); return 0;
}
