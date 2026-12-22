/* Payload bytes per stream for one tuning. Not part of `make test`; see tests/lz/RESULTS.md.
   A negative BLOCK_KIB lets aer_lz_split cut blocks of that size.
   usage: ablate WLOG BLOCK_KIB HASH_LOG CHAIN_LOG DEPTH NICE LAZY ARRIVALS PASSES FILE... */
#include "lz/lz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { LIT, LL, ML, OF, EXTRA, TABLES, OTHER, PARTS };

static size_t varint(const uint8_t **p) {
    size_t v = 0;
    for (unsigned s = 0;; s += 7) {
        v |= (size_t)(**p & 127) << s;
        if (*(*p)++ < 128) return v;
    }
}
/* Splits a payload that aer_lz_decode has already accepted. */
static void account(const uint8_t *p, size_t n, uint64_t *part, uint64_t *nseq_sum, uint64_t *nlit_sum) {
    const uint8_t *begin = p, *end = p + n;
    size_t nseq = varint(&p), nlit = varint(&p);
    part[OTHER] += (size_t)(p - begin);
    *nseq_sum += nseq;
    *nlit_sum += nlit;
    for (int k = LIT; k <= OF; k++) {
        size_t count = k == LIT ? nlit : nseq;
        if (!count) continue;
        unsigned mode = *p++;
        part[OTHER]++;
        if (mode < 2) {
            size_t m = mode ? 1 : count;
            part[k] += m;
            p += m;
            continue;
        }
        const uint8_t *t = p;
        unsigned total = *p++ + 1u, at = 0, nib = 0;
        while (at < total) {
#define NIB() (nib++ & 1 ? *p++ >> 4 : *p & 15)
            unsigned c = NIB();
            if (c < 13) at++;
            else if (c < 15) at += NIB() + 3u;
            else { unsigned hi = NIB(); at += 16 * hi + NIB() + 19u; }
        }
        p += nib & 1;
        size_t bytes = varint(&p);
        part[TABLES] += (size_t)(p - t);
        part[k] += bytes;
        p += bytes;
    }
    part[EXTRA] += (size_t)(end - p);
}

int main(int argc, char **argv) {
    if (argc < 11) return fputs("see the comment at the top of ablate.c\n", stderr), 2;
    int v[10];
    for (int i = 1; i < 10; i++) v[i] = atoi(argv[i]);
    lz_tuning t = {(uint8_t)v[3], (uint8_t)v[4], (uint16_t)v[5], (uint16_t)v[6], (uint8_t)v[7],
                   (uint8_t)v[8], (uint8_t)v[9]};
    uint32_t wlog = (uint32_t)v[1], block = (uint32_t)abs(v[2]) << 10;
    int split = v[2] < 0;
    static const aer_allocator heap;
    uint64_t part[PARTS] = {0}, in = 0, out = 0, seqs = 0, lits = 0;
    double sec = 0;
    for (int f = 10; f < argc; f++) {
        FILE *fp = fopen(argv[f], "rb");
        if (!fp || fseek(fp, 0, SEEK_END)) return perror(argv[f]), 1;
        size_t n = (size_t)ftell(fp);
        rewind(fp);
        uint8_t *src = malloc(n + 1), *dec = malloc(n + 1), *pay = malloc(block + 1024);
        aer_lz *z = lz_new_tuned(&heap, &t, wlog);
        if (!src || !dec || !pay || !z || fread(src, 1, n, fp) != n) return 1;
        fclose(fp);
        aer_lz_reset(z);
        uint64_t size = 0;
        for (uint32_t pos = 0, stop = 0; pos < n;) {
            if (pos >= stop) stop = n - pos < block ? (uint32_t)n : pos + block;
            uint32_t end = stop;
            uint32_t lo = pos > 1u << wlog ? pos - (1u << wlog) : 0;
            clock_t c = clock();
            if (split) end = aer_lz_split(z, src, lo, pos, stop);
            size_t k = aer_lz_encode(z, src, lo, pos, end, pay, end - pos - 1);
            sec += (double)(clock() - c) / CLOCKS_PER_SEC;
            if (k) {
                if (aer_lz_decode(pay, k, dec, lo, pos, end) || memcmp(dec + pos, src + pos, end - pos))
                    return fputs("ROUND TRIP FAILED\n", stderr), 1;
                account(pay, k, part, &seqs, &lits);
            } else {
                memcpy(dec + pos, src + pos, end - pos);
                k = end - pos;
                part[OTHER] += k;
            }
            size += k + 7;      /* block header */
            part[OTHER] += 7;
            pos = end;
        }
        const char *name = strrchr(argv[f], '/');
        fprintf(stderr, "  %-18s %9zu %9llu\n", name ? name + 1 : argv[f], n, (unsigned long long)size);
        in += n;
        out += size;
        aer_lz_free(z);
        free(src);
        free(dec);
        free(pay);
    }
    printf("in %llu out %llu | lit %llu ll %llu ml %llu of %llu extra %llu tables %llu other %llu | "
           "nseq %llu nlit %llu | %.2f MiB/s\n", (unsigned long long)in, (unsigned long long)out,
           (unsigned long long)part[LIT], (unsigned long long)part[LL], (unsigned long long)part[ML],
           (unsigned long long)part[OF], (unsigned long long)part[EXTRA], (unsigned long long)part[TABLES],
           (unsigned long long)part[OTHER], (unsigned long long)seqs, (unsigned long long)lits,
           (double)in / 1048576 / (sec > 0 ? sec : 1e-9));
    return 0;
}
