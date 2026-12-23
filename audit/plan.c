/* Shows what the level 10 planner did: per CM block model, threshold, RESET; then decode CPU against the limit
   10 s / 100 MiB + 0.25 s. usage: plan FRAME */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "aer.h"
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    FILE *f = fopen(argv[1], "rb"); if (!f) return 2;
    fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f), at, m, raw = 0; rewind(f);
    uint8_t *y = malloc(n); if (!y || fread(y, 1, n, f) != n) return 2;
    aer_frame_info fi; aer_block_info b;
    if (aer_read_frame_info(y, n, &fi)) return 1;
    at = fi.header_size;
    do {
        if (aer_read_block_info(y + at, n - at, &b)) return 1;
        at += b.header_size;
        printf("  %s%s %10u -> %8u", (const char *[]){"raw", "run", "lz ", "cm "}[b.type], b.reset ? " RESET" : "      ", b.raw_len, b.payload_len);
        if (b.type == 3) printf("  model %u size %u thr %u", y[at] >> 4, y[at] & 15, y[at + 1]);
        putchar('\n');
        at += b.payload_len; raw += b.raw_len;
    } while (!b.last);
    aer_limits l; aer_limits_init(&l);
    uint8_t *z = malloc(raw + 1); clock_t t = clock();
    aer_status s = aer_decode(z, raw, &m, y, n, NULL, &l);
    double cpu = (double)(clock() - t) / CLOCKS_PER_SEC, lim = 0.25 + 10.0 * (double)raw / 104857600;
    printf("%s: decode %.2f s CPU, limit %.2f s (%.2fx) %s\n", aer_strerror(s), cpu, lim, cpu / lim, cpu > lim ? "OVER" : "ok");
    return s != 0;
}
