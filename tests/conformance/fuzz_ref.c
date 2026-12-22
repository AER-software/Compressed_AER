/* Mutation fuzzing of the reference decoder, in process. Build with ASan and UBSan.
   Usage: fuzz_ref ITERATIONS SEED FRAME...      (frames above 4 KiB are ignored)
   Every input and output lives in its own exact-size or fresh heap block, so stray accesses are caught. */
#define AER_REF_NO_MAIN
#include "../../reference/aer_ref.c"

enum { MAX_FRAME = 4096, MAX_SEEDS = 512, MAX_OUTPUT = 1 << 16 };

static struct { uint8_t *p; size_t n; } seeds[MAX_SEEDS];
static uint64_t state;

static uint32_t rnd(uint32_t below)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return (uint32_t)((state >> 32) * below >> 32);
}

/* Repairs magic, flags and header check, so that most mutations get past the header. */
static void fix_header(uint8_t *p, size_t n)
{
    size_t i = 6;
    if (n < 7) return;
    memcpy(p, "AER\1", 4);
    p[4] &= 3;
    if (p[4] & 1)
        while (i < n && p[i++] & 0x80) { }
    if (i < n) p[i] = (uint8_t)ref_xxh64(p, i, 0);
}

static size_t mutate(uint8_t *p, size_t n, size_t cap)
{
    static const uint8_t special[] = { 0, 1, 2, 3, 0x0D, 0x0F, 0x7F, 0x80, 0xD0, 0xFF };
    size_t at = n ? rnd((uint32_t)n) : 0, len = 1 + rnd(8);
    if (n == 0) return n;
    switch (rnd(7)) {
    case 0: p[at] ^= (uint8_t)(1u << rnd(8)); return n;
    case 1: p[at] = (uint8_t)rnd(256); return n;
    case 2: p[at] = special[rnd(sizeof special)]; return n;
    case 3: p[at] = (uint8_t)(p[at] + rnd(9) - 4); return n;
    case 4:                                  /* delete */
        if (len > n - at) len = n - at;
        memmove(p + at, p + at + len, n - at - len);
        return n - len;
    case 5:                                  /* insert */
        if (len > cap - n) return n;
        memmove(p + at + len, p + at, n - at);
        for (size_t i = 0; i < len; i++) p[at + i] = (uint8_t)rnd(256);
        return n + len;
    default: {                               /* overwrite with a piece of another frame */
        uint32_t k = rnd(MAX_SEEDS);
        while (!seeds[k].p) k = k ? k / 2 : 0;
        size_t from = rnd((uint32_t)seeds[k].n);
        len = 1 + rnd(32);
        if (len > seeds[k].n - from) len = seeds[k].n - from;
        if (len > n - at) len = n - at;
        memcpy(p + at, seeds[k].p + from, len);
        return n;
    }
    }
}

int main(int argc, char **argv)
{
    static uint8_t work[MAX_FRAME + 256];
    uint64_t results[IOERR + 1] = { 0 }, iterations;
    uint32_t nseeds = 0;
    if (argc < 4 || !ref_xxh64_ok()) return 2;
    iterations = strtoull(argv[1], NULL, 10);
    state = strtoull(argv[2], NULL, 10) * 0x9E3779B97F4A7C15u + 1;
    for (int i = 3; i < argc && nseeds < MAX_SEEDS; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (!f) return 2;
        size_t n = fread(work, 1, sizeof work, f);
        fclose(f);
        if (n == 0 || n > MAX_FRAME) continue;
        if (!(seeds[nseeds].p = malloc(n))) return 2;
        memcpy(seeds[nseeds].p, work, n);
        seeds[nseeds++].n = n;
    }
    if (nseeds == 0) return 2;

    for (uint64_t i = 0; i < iterations; i++) {
        uint32_t s = rnd(nseeds);
        size_t n = seeds[s].n;
        memcpy(work, seeds[s].p, n);
        for (uint32_t k = 1 + rnd(3); k > 0; k--) n = mutate(work, n, sizeof work);
        if (rnd(8)) fix_header(work, n);

        uint8_t *exact = malloc(n ? n : 1);
        if (!exact) return 2;
        memcpy(exact, work, n);
        input in = { exact, n, 0 };
        bytes out = { 0 };
        err e = decode_frame(&in, MAX_OUTPUT, &out);
        results[e]++;
        if (in.pos > n || out.n > MAX_OUTPUT) {
            fprintf(stderr, "bounds violated at iteration %llu\n", (unsigned long long)i);
            return 1;
        }
        free(out.p);
        free(exact);
    }
    printf("%llu inputs from %u frames:", (unsigned long long)iterations, nseeds);
    for (int e = 0; e <= IOERR; e++)
        if (results[e]) printf(" %s %llu", err_name[e], (unsigned long long)results[e]);
    putchar('\n');
    for (uint32_t k = 0; k < nseeds; k++) free(seeds[k].p);
    return 0;
}
