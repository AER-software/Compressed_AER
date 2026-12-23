/* Randomized round trips: every level, random window/block/reset/chunk schedules.
   For each case: stream encode twice (other chunking, other allocator fill) -> same bytes; frame size within the
   bound of FORMAT.md 2; peak heap <= aer_encoder_memory; decode with src/ (random chunks, max_memory = measured peak)
   and with reference/. usage: diff CASES SEED [LEVEL_LO LEVEL_HI [MAXLOG]] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aer.h"
#include "ref_shim.h"
#include "gen.h"

static uint64_t case_seed; static aer_params cur; static size_t cur_n;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n  case %llu level %d wlog %u block %u reset %u sum %d size %lld n %zu\n", \
    __FILE__, __LINE__, #c, (unsigned long long)case_seed, cur.level, cur.window_log, cur.block_size, cur.reset_blocks, \
    cur.checksum, (long long)cur.content_size, cur_n); fflush(stdout); exit(1); } } while (0)

typedef struct { size_t live, peak; int fill; } heap;
static void *h_alloc(void *o, size_t n) {
    heap *h = o; uint8_t *p = malloc(n + 16);
    if (!p) return NULL;
    *(size_t *)(void *)p = n; memset(p + 16, h->fill, n);
    h->live += n; if (h->live > h->peak) h->peak = h->live;
    return p + 16;
}
static void h_free(void *o, void *q) { heap *h = o; uint8_t *p = (uint8_t *)q - 16; h->live -= *(size_t *)(void *)p; free(p); }

static size_t enc(const uint8_t *x, size_t n, uint8_t *y, size_t cap, aer_params p, heap *h, uint32_t cl) {
    p.allocator = (aer_allocator){h_alloc, h_free, h};
    aer_enc *e; size_t i = 0, o = 0, used, made; aer_status s;
    CHECK(aer_enc_new(&e, &p) == AER_OK);
    while (i < n) {
        size_t a = 1 + rnd(cl), b = rnd(8) ? 1 + rnd(cl) : 0;
        if (a > n - i) a = n - i;
        if (b > cap - o) b = cap - o;
        s = aer_enc_update(e, x + i, a, &used, y + o, b, &made);
        CHECK(s >= 0 && used <= a && made <= b && (s == AER_MORE ? made == b : used == a));
        i += used; o += made;
    }
    do {
        size_t b = 1 + rnd(cl);
        if (b > cap - o) b = cap - o;
        s = aer_enc_finish(e, y + o, b, &made);
        CHECK(s >= 0 && made <= b); o += made;
    } while (s == AER_MORE);
    aer_enc_free(e);
    CHECK(h->live == 0);
    return o;
}

int main(int argc, char **argv) {
    uint64_t cases = strtoull(argv[1], NULL, 10), seed0 = strtoull(argv[2], NULL, 10), in_bytes = 0, blocks[4] = {0}, resets = 0, slides = 0;
    int l0 = argc > 4 ? atoi(argv[3]) : 0, l1 = argc > 4 ? atoi(argv[4]) : 11;
    unsigned maxlog = argc > 5 ? (unsigned)atoi(argv[5]) : 19;
    double worst_mem = 0, worst_dec = 0;
    for (uint64_t c = 0; c < cases; c++) {
        case_seed = seed0 + c; rs = case_seed * 0x9E3779B97F4A7C15u | 1; for (int i = 0; i < 9; i++) rnd(2);
        aer_params p; aer_params_init(&p);
        p.level = l0 + (int)rnd((uint32_t)(l1 - l0 + 1));
        size_t n = rnd(20) ? rlog(maxlog) + rnd(1000) : rnd(6);
        p.window_log = rnd(5) ? 10 + rnd(rnd(3) ? 5 : 9) : 0;
        uint32_t w = p.window_log ? 1u << p.window_log : 1u << 16;
        switch (rnd(4)) {
        case 0: p.block_size = 0; break;
        case 1: p.block_size = 1 + rnd(w); break;
        case 2: p.block_size = w; break;
        default: p.block_size = 1 + rlog(p.window_log ? p.window_log : 16) % w;
        }
        if (!p.window_log) p.block_size = 0;
        if (p.block_size && n / p.block_size > 3000) n = 3000u * p.block_size;
        p.reset_blocks = rnd(3) ? 0 : 1 + rlog(6);
        /* a CM reset costs 15 MiB of memset */
        if (p.level >= 10 && p.block_size && p.reset_blocks && n / p.block_size / p.reset_blocks > 40) p.reset_blocks = (uint32_t)(n / p.block_size / 40 + 1);
        p.checksum = rnd(4) != 0;
        p.content_size = rnd(2) ? n : UINT64_MAX;
        cur = p; cur_n = n;
        uint8_t *x = malloc(n + 1);
        generate(x, n, w);
        size_t b = p.block_size ? p.block_size : p.window_log && p.window_log < 18 ? w : 1024;
        size_t cap = n + 21 + 5 * (n / (b < 4096 ? b : 4096) + 3);
        uint8_t *y = malloc(cap), *y2 = malloc(cap), *z = malloc(n + 1), *ro;
        heap h = {0, 0, 0xA5}, h2 = {0, 0, 0x00};
        uint32_t cl = 1u << rnd(20);
        if (cl < n / 4096) cl = (uint32_t)(n / 4096) + 1;
        size_t len = enc(x, n, y, cap, p, &h, cl);
        size_t mem = aer_encoder_memory(&p);
        CHECK(h.peak <= mem || !n);
        if (mem && (double)h.peak / (double)mem > worst_mem) worst_mem = (double)h.peak / (double)mem;
        if (rnd(4) == 0) { size_t l2 = enc(x, n, y2, cap, p, &h2, 1u << 20); CHECK(l2 == len && !memcmp(y, y2, len)); }

        /* walk blocks: count, FORMAT expansion bound, reset spacing */
        aer_frame_info fi; aer_block_info bi; size_t at, K = 0, raw = 0, since = 0;
        CHECK(aer_read_frame_info(y, len, &fi) == AER_OK); at = fi.header_size;
        do {
            CHECK(aer_read_block_info(y + at, len - at, &bi) == AER_OK);
            at += bi.header_size + bi.payload_len; raw += bi.raw_len; K++; blocks[bi.type]++; resets += (uint64_t)bi.reset;
            since = bi.reset ? 1 : since + 1;
            { size_t b = p.block_size ? p.block_size : bi.raw_len, least = p.level >= 10 && b ? (65535 + b) / b : 0;   /* aer.h: 64 KiB between CM restarts */
              CHECK(!p.reset_blocks || since <= (p.reset_blocks > least ? p.reset_blocks : least)); }
        } while (!bi.last);
        CHECK(raw == n && at + (p.checksum ? 4u : 0u) == len && len <= n + 21 + 5 * K);
        slides += n >> fi.window_log;

        /* src decoder */
        aer_limits l; aer_limits_init(&l); heap hd = {0, 0, 0x5A};
        l.max_memory = SIZE_MAX; l.max_output = n; l.allocator = (aer_allocator){h_alloc, h_free, &hd};
        for (int round = 0; round < 2; round++) {   /* second round: exactly the peak of the first must suffice */
            aer_dec *d; size_t i = 0, o = 0, used, made; aer_status s;
            CHECK(aer_dec_new(&d, &l) == AER_OK);
            do {
                size_t a = rnd(cl + 1), r = rnd(cl + 1);
                if (a > len - i) a = len - i;
                if (r > n - o) r = n - o;
                s = aer_dec_update(d, y + i, a, &used, z + o, r, &made);
                CHECK(s >= 0 && used <= a && made <= r); i += used; o += made;
            } while (s == AER_MORE);
            aer_dec_free(d);
            CHECK(!hd.live && i == len && o == n && !memcmp(x, z, n));
            if (round == 0) { l.max_memory = hd.peak; if ((double)hd.peak > worst_dec) worst_dec = (double)hd.peak; hd.peak = 0; }
            else CHECK(hd.peak <= l.max_memory);
            if (rnd(4)) break;
        }
        size_t rn, ru; int e = ref_decode(y, len, n, &ro, &rn, &ru);
        CHECK(e == 0 && rn == n && ru == len && (!n || !memcmp(ro, x, n)));
        free(ro); free(x); free(y); free(y2); free(z);
        in_bytes += n;
        if ((c + 1) % 1000 == 0) { printf("%llu cases\n", (unsigned long long)(c + 1)); fflush(stdout); }
    }
    printf("ok: %llu cases, %llu bytes, blocks raw %llu run %llu lz %llu cm %llu, %llu resets, %llu windows of content; encoder peak/declared <= %.4f, decoder peak %.1f MiB\n",
        (unsigned long long)cases, (unsigned long long)in_bytes, (unsigned long long)blocks[0], (unsigned long long)blocks[1], (unsigned long long)blocks[2],
        (unsigned long long)blocks[3], (unsigned long long)resets, (unsigned long long)slides, worst_mem, worst_dec / 1048576);
    return 0;
}
