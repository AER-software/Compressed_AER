/* Differential fuzzing: the library and the reference decoder must agree on damaged frames. Usage: fuzz_diff ITERATIONS SEED FRAME...
   Agreement: the same content, or both refuse. One exception, stated in FORMAT.md section 9: rows of a BWT block that do not fit may be found
   by the reference only; without a checksum the library then delivers other content. */
#define AER_REF_NO_MAIN
#include "../../reference/aer_ref.c"
#include "aer.h"
#include "bwt/bwt.h"

enum { MAX_SEEDS = 64, MAX_OUTPUT = 1 << 21 };
static struct { uint8_t *p; size_t n; } seeds[MAX_SEEDS];
static uint64_t state;
static uint32_t rnd(uint32_t below)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return (uint32_t)((state >> 32) * below >> 32);
}
static int has_bwt(const uint8_t *p, size_t n)
{
    aer_frame_info f;
    aer_block_info b;
    if (aer_read_frame_info(p, n, &f)) return 0;
    for (size_t i = f.header_size; i < n && !aer_read_block_info(p + i, n - i, &b); i += b.header_size + b.payload_len) if (b.type == 5) return 1;
    return 0;
}
/* The encoder uses the dense BWT stage only for large files, so make a small frame of one such block from the content of seed k. */
static int add_dense(uint32_t k)
{
    aer_allocator a = { 0 };
    aer_frame_info f;
    aer_limits l;
    size_t n, z;
    aer_limits_init(&l);
    uint8_t *x = malloc(MAX_OUTPUT), *t = malloc(MAX_OUTPUT), *o = malloc(MAX_OUTPUT + 64);
    if (!x || !t || !o || aer_read_frame_info(seeds[k].p, seeds[k].n, &f) || aer_decode(x, MAX_OUTPUT, &n, seeds[k].p, seeds[k].n, NULL, &l)) return 0;
    z = aer_bwt_encode(&a, 1, 1, x, (uint32_t)n, t, n - 1);
    if (!z || z == SIZE_MAX) return 0;
    size_t h = f.header_size;
    memcpy(o, seeds[k].p, h);
    o[h++] = 5 | 8 | 128;       /* BWT, RESET, LAST */
    for (size_t v = n; ; v >>= 7) { o[h++] = (uint8_t)(v & 127) | (v > 127 ? 128 : 0); if (v < 128) break; }
    for (size_t v = z; ; v >>= 7) { o[h++] = (uint8_t)(v & 127) | (v > 127 ? 128 : 0); if (v < 128) break; }
    memcpy(o + h, t, z);
    memcpy(o + h + z, seeds[k].p + seeds[k].n - 4, 4);
    seeds[MAX_SEEDS - 1].p = o;
    seeds[MAX_SEEDS - 1].n = h + z + 4;
    free(x);
    free(t);
    return 1;
}
/* Appends a varint. */
static size_t number(uint8_t *o, size_t v) { size_t n = 0; for (;; v >>= 7) { o[n++] = (uint8_t)(v & 127) | (v > 127 ? 128 : 0); if (v < 128) return n; } }
/* A frame of coded text (section 10): a dictionary, sound or not, then raw and run blocks of random items over it, then perhaps plain content. */
static size_t craft(uint8_t *o)
{
    static uint8_t d[1 << 16], y[1 << 12], z[1 << 17];
    for (;;) {
        size_t n = 0, k = 3 + rnd(rnd(2) ? 6 : 200), at = 0;
        int bad = rnd(8) == 0;
        d[n++] = (uint8_t)k;
        d[n++] = (uint8_t)rnd((uint32_t)k - 1 + (uint32_t)bad);
        for (size_t i = 0; i < k; i++) d[n++] = (uint8_t)(i * 255 / k + (bad ? rnd(3) : 0));
        for (uint32_t words = 20 + rnd(600); words--;) {
            for (uint32_t l = 1 + rnd(rnd(40) ? 12 : bad ? 60 : 40); l--;) d[n++] = (uint8_t)("etaoin srhldTE\200\377-5"[rnd(18)]);
            d[n++] = 10;
        }
        if (bad && rnd(3) == 0) n--;
        aer_params p;
        aer_params_init(&p);
        p.level = 12;
        aer_frame_info f;
        aer_block_info b;
        if (aer_encode(z, sizeof z, &at, d, n, &p) || aer_read_frame_info(z, at, &f) || aer_read_block_info(z + f.header_size, at, &b) || b.type != 4) continue;
        static const uint8_t magic[6] = {0x41, 0x45, 0x52, 1, 0, 20};
        memcpy(o, magic, 6);
        o[6] = (uint8_t)ref_xxh64(o, 6, 0);
        size_t h = 7;
        o[h++] = 6 | 8;
        h += number(o + h, n);
        h += number(o + h, b.payload_len);
        memcpy(o + h, z + f.header_size + b.header_size, b.payload_len);
        h += b.payload_len;
        for (uint32_t left = 1 + rnd(4); left--;) {
            size_t m = 1 + rnd(rnd(3) ? 6 : rnd(9) ? 60 : 3000);
            int run = rnd(6) == 0, sound = rnd(4) && d[1] > 0;      /* sound: only words that surely exist */
            for (size_t i = 0; i < m; i++) y[i] = rnd(3) ? d[sound ? 4 + rnd(d[1] < 20 ? d[1] : 20) : 2 + rnd((uint32_t)k)] : (uint8_t)("aeTZ .,\n\200"[rnd(9)]);
            o[h++] = (uint8_t)(run ? 1 : 0) | (left || rnd(3) == 0 ? 0 : 128);
            h += number(o + h, m);
            memcpy(o + h, y, run ? 1 : m);
            h += run ? 1 : m;
        }
        o[h++] = (uint8_t)(rnd(4) ? 8 | 128 : 128);
        h += number(o + h, 5);
        memcpy(o + h, "plain", 5);
        return h + 5 - rnd(40) / 39;
    }
}
int main(int argc, char **argv)
{
    uint64_t crafted = 0, good = 0, refused = 0, rows = 0, iterations;
    uint32_t nseeds = 0;
    if (argc < 4 || !self_check()) return 2;
    iterations = strtoull(argv[1], NULL, 10);
    state = strtoull(argv[2], NULL, 10) * 0x9E3779B97F4A7C15u + 1;
    for (int i = 3; i < argc && nseeds < MAX_SEEDS - 1; i++) {
        FILE *f = fopen(argv[i], "rb");
        bytes b = { 0 };
        if (!f || read_file(f, &b)) return 2;
        fclose(f);
        seeds[nseeds].p = b.p;
        seeds[nseeds++].n = b.n;
    }
    uint32_t bwt = 0;
    for (uint32_t k = 0; k < nseeds; k++) if (has_bwt(seeds[k].p, seeds[k].n)) bwt = k + 1;
    if (!bwt || !add_dense(bwt - 1)) { fprintf(stderr, "no BWT frame among the seeds\n"); return 2; }
    seeds[nseeds++] = seeds[MAX_SEEDS - 1];
    uint8_t *w = malloc(MAX_OUTPUT);
    if (!w) return 2;
    for (uint64_t i = 0; i < iterations; i++) {
        uint32_t s = rnd(nseeds);
        int hand = i % 4 == 3;
        size_t n = hand ? craft(w) : seeds[s].n, m = 0, used = 0;
        uint8_t *p = malloc(n);
        if (!p) return 2;
        memcpy(p, hand ? w : seeds[s].p, n);
        if (!hand) {
        /* half of the damage goes to the first bytes, where headers and tables are; the checksum flag is cleared to look behind it */
        for (uint32_t k = i % 16 ? 1 + rnd(3) : 0; k > 0; k--) p[8 + rnd(rnd(2) ? (uint32_t)n - 8 : 120)] ^= (uint8_t)(1u << rnd(8));
        size_t h = 6;
        p[4] &= 1;
        if (p[4] & 1) while (h < n && p[h++] & 0x80) { }
        p[h] = (uint8_t)ref_xxh64(p, h, 0);
        }
        aer_limits l;
        aer_limits_init(&l);
        l.max_output = MAX_OUTPUT;
        l.threads = 1 + (int)(i % 3);
        input in = { p, n, 0 };
        bytes out = { 0 };
        err e = decode_frame(&in, MAX_OUTPUT, &out);
        aer_status st = aer_decode(w, MAX_OUTPUT, &m, p, n, &used, &l);
        int same = e == OK ? !st && m == out.n && used == in.pos && !memcmp(w, out.p, m) : st != AER_OK;
        if (!same && e == CORRUPT && !st && has_bwt(p, n)) { rows++; same = 1; }
        if (!same) {
            fprintf(stderr, "decoders disagree at iteration %llu, frame %u: reference %s, library %s\n", (unsigned long long)i, s, err_name[e], aer_strerror(st));
            FILE *f = fopen("fuzz_diff.aer", "wb");
            if (f) { fwrite(p, 1, n, f); fclose(f); }
            return 1;
        }
        if (e == OK) good++, crafted += (uint64_t)hand; else refused++;
        free(out.p);
        free(p);
    }
    if (iterations > 999 && crafted < iterations / 50) { fprintf(stderr, "only %llu crafted frames are sound\n", (unsigned long long)crafted); return 1; }
    printf("fuzz_diff: %llu frames decoded alike, %llu refused by both, %llu with rows only the reference checks\n",
           (unsigned long long)good, (unsigned long long)(refused - rows), (unsigned long long)rows);
    for (uint32_t k = 0; k < nseeds; k++) free(seeds[k].p);
    free(w);
    return 0;
}
