/* Reference for the strict reading of bench/RC2_PROTOCOL.md: Deflate-6 on all cores. Independent chunks of 1 MiB through libdeflate 6, with a table of sizes so that they
   can be decoded in parallel. Not an exchange format. usage: pdeflate c|d THREADS IN OUT
   build: cc -std=c17 -O2 -Isrc -I$(brew --prefix libdeflate)/include bench/pdeflate.c src/par.c -L$(brew --prefix libdeflate)/lib -ldeflate -lpthread -o pdeflate */
#include <libdeflate.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "par.h"
enum { C = 1 << 20, ROOM = C + C / 16 };
static uint8_t *in, *out;
static uint64_t n, *at;         /* at[j]: start of coded chunk j in the file */
static uint32_t *z;
static int bad;
static struct libdeflate_compressor *lc[PAR_MAX];
static struct libdeflate_decompressor *ld[PAR_MAX];
static size_t raw(unsigned j) { uint64_t left = n - (uint64_t)j * C; return left < C ? (size_t)left : C; }
static void enc(void *v, unsigned j, unsigned w) {
    (void)v;
    if (!(z[j] = (uint32_t)libdeflate_deflate_compress(lc[w], in + (uint64_t)j * C, raw(j), out + (uint64_t)j * ROOM, ROOM))) bad = 1;
}
static void dec(void *v, unsigned j, unsigned w) {
    (void)v;
    if (libdeflate_deflate_decompress(ld[w], in + at[j], z[j], out + (uint64_t)j * C, raw(j), NULL)) bad = 1;
}
int main(int argc, char **argv) {
    if (argc != 5) return 2;
    int t = atoi(argv[2]);
    FILE *f = fopen(argv[3], "rb"), *g = fopen(argv[4], "wb");
    if (!f || !g || t < 1 || t > PAR_MAX || fseek(f, 0, SEEK_END)) return 2;
    uint64_t len = (uint64_t)ftell(f);
    rewind(f);
    in = malloc(len + 1);
    if (!in || fread(in, 1, len, f) != len) return 2;
    int pack = argv[1][0] == 'c';
    if (!pack && len < 8) return 1;
    n = pack ? len : *(uint64_t *)(void *)in;
    unsigned k = (unsigned)((n + C - 1) / C);
    z = malloc(4 * (size_t)k + 4);
    at = malloc(8 * (size_t)k + 8);
    out = malloc((size_t)k * (pack ? ROOM : C) + 1);
    if (!z || !at || !out) return 2;
    for (int i = 0; i < t; i++) if (pack) lc[i] = libdeflate_alloc_compressor(6); else ld[i] = libdeflate_alloc_decompressor();
    if (pack) {
        par_for(t, k, enc, NULL);
        fwrite(&n, 8, 1, g);
        fwrite(z, 4, k, g);
        for (unsigned j = 0; j < k; j++) fwrite(out + (uint64_t)j * ROOM, 1, z[j], g);
    } else {
        uint64_t p = 8 + 4 * (uint64_t)k;
        if (p > len) return 1;
        for (unsigned j = 0; j < k; j++) { z[j] = ((uint32_t *)(void *)(in + 8))[j]; at[j] = p; p += z[j]; }
        if (p != len) return 1;
        par_for(t, k, dec, NULL);
        fwrite(out, 1, n, g);
    }
    return bad || fclose(g);
}
