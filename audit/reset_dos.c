/* Cost of hostile frames: many CM blocks that each RESET (from C-0.6 on, 64 KiB each) the largest model. Bytes in and out are tiny, so neither
   max_output nor max_memory helps. usage: reset_dos BLOCKS SIZECODE */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "aer.h"
#include "internal.h"
#include "entropy/cm.h"
#define XXH_INLINE_ALL
#include "xxhash.h"
static size_t vi(uint8_t *q, size_t v) { size_t n = 0; while (v > 127) { q[n++] = (uint8_t)(v | 128); v >>= 7; } q[n++] = (uint8_t)v; return n; }
int main(int argc, char **argv) {
    int nb = argc > 1 ? atoi(argv[1]) : 100; unsigned s = argc > 2 ? (unsigned)atoi(argv[2]) : 11;
    static const aer_allocator A = {0}; static uint8_t x[65536], p[65536];
    for (int i = 0; i < 65536; i++) x[i] = i & 1 ? 0xff : 0xfe;
    size_t k = 0; uint32_t raw = 0;
    for (raw = 65536; raw <= 65536; raw++) { aer_cm *z = aer_cm_new(&A, s); k = aer_cm_encode(z, x, 0, 0, raw, p, raw - 1); aer_cm_free(z); if (k) break; }
    uint8_t *y = malloc((size_t)nb * 400 + 32); size_t n = 6;
    memcpy(y, "AER\1", 4); y[4] = 0; y[5] = 16; y[6] = (uint8_t)XXH64(y, 6, 0); n = 7;
    for (int i = 0; i < nb; i++) { y[n++] = (uint8_t)(3 | 8 | (i == nb - 1 ? 128 : 0)); n += vi(y + n, raw); n += vi(y + n, k); memcpy(y + n, p, k); n += k; }
    aer_limits l; aer_limits_init(&l);
    uint8_t *w = malloc((size_t)nb * raw); size_t m; clock_t t = clock();
    aer_status st = aer_decode(w, (size_t)nb * raw, &m, y, n, NULL, &l);
    double c = (double)(clock() - t) / CLOCKS_PER_SEC;
    printf("size code %u: %s, %zu bytes in, %zu out, %.3f s CPU, %.2f ms per %zu-byte block, %.0f s per MiB of input, limit by protocol for this output %.2f s\n",
        s, aer_strerror(st), n, m, c, 1000 * c / nb, k + 3, c / (double)n * 1048576, 0.25 + 10.0 * (double)m / 104857600);
    return 0;
}
