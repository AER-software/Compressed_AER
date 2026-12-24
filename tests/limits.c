/* A memory limit that suffices for one thread suffices for any number, for every order of blocks. src/aer.c itself runs here, with the work of the codecs left out:
   only its accounting is tested. Idea and first version: the auditor of RC2 (audit/RC2-candidate2.md, D2). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define XXH_INLINE_ALL
#include "xxhash.h"
#include "aer.h"
#include "internal.h"
#include "bwt/bwt.h"
#include "entropy/cm.h"
#include "lza/lza.h"
#include "pack.h"
static size_t in_use;
static void *get(void *o, size_t n) { size_t *p = malloc(n + 64); (void)o; if (!p) exit(2); *p = n; in_use += n; return (char *)p + 64; }
static void put(void *o, void *v) { (void)o; if (v) { size_t *p = (void *)((char *)v - 64); in_use -= *p; free(p); } }
static const aer_allocator counted = {get, put, NULL};
static aer_cm *fake_cm(const aer_allocator *a, unsigned cfg) { return aer_alloc(a, aer_cm_memory(cfg)); }
static void fake_free(aer_cm *m) { if (m) aer_dealloc(&counted, m); }
static void *copy(void *to, const void *from, size_t n) { return memcpy(to, from, n > 64 ? 64 : n); }
#undef XXH64_update
#define XXH64_update(...) ((void)0)
#define aer_cm_new fake_cm
#define aer_cm_free fake_free
#define aer_cm_slide(m, d) ((void)(d))
#define aer_cm_reset(...) ((void)0)
#define aer_cm_decode(...) AER_OK
#define aer_lz_decode(in, n, x, lo, at, end) ((void)(lo), (void)(end), AER_OK)
#define aer_bwt_decode(...) AER_OK
/* LZA blocks pass through a queue instead; the slots are never full, which only makes more blocks wait. */
static aer_lza_job queue[64];
static unsigned put_n, taken_n;
#define aer_unpack_put(u, ...) ((void)(u), queue[put_n++ % 64] = *(__VA_ARGS__))
#define aer_unpack_next(u) (&queue[taken_n % 64])
#define aer_unpack_take(...) (taken_n++, AER_OK)
#undef memcpy
#undef memmove
#define memcpy copy
#define memmove(to, from, n) ((void)(n))
#include "../src/aer.c"
#undef memcpy
#undef memmove

static uint32_t seed = 11;
static uint32_t rnd(uint32_t n) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (uint32_t)((uint64_t)seed * n >> 32); }
enum { MOST = 40 };
static uint8_t *frame, *sink;
static size_t len, touched[MOST];
static unsigned blocks, kinds;

static void make(void) {
    unsigned wlog = 24 + rnd(4);
    kinds = rnd(3);
    size_t at = 6;
    while (blocks) memset(frame + touched[--blocks], 0, 24);
    memcpy(frame, "AER\1", 4);
    frame[4] = 0;
    frame[5] = (uint8_t)wlog;
    frame[at] = (uint8_t)XXH64(frame, at, 0);
    at++;
    for (unsigned n = 2 + rnd(MOST - 2); blocks < n; blocks++) {
        unsigned type = kinds == 0 ? T_LZA + rnd(2) : kinds == 1 ? T_CM + rnd(2) : T_LZ + rnd(4);
        uint32_t raw = type == T_BWT ? 1 + rnd(256) : 16, pay;
        raw <<= 16;
        pay = raw / 16 * (1 + rnd(15));
        touched[blocks] = at;
        frame[at++] = (uint8_t)(type | (!blocks || !rnd(4) ? TAG_RESET : 0) | (blocks + 1 == n ? TAG_LAST : 0));
        at += aer_put_varint(frame + at, raw);
        at += aer_put_varint(frame + at, pay);
        at += pay;                                      /* zeros; the first byte of a CM payload is its configuration */
    }
    len = at;
}
static aer_status decode(size_t limit, int threads, size_t piece) {
    aer_limits l;
    aer_dec *d;
    put_n = taken_n = 0;
    aer_limits_init(&l);
    l.allocator = counted;
    l.max_memory = limit;
    l.threads = threads;
    aer_status s = aer_dec_new(&d, &l);
    if (s) return s;
    s = AER_MORE;
    for (size_t at = 0, used, made; s == AER_MORE;) {
        size_t n = min_sz(piece, len - at);
        s = aer_dec_update(d, frame + at, n, &used, sink, (size_t)1 << 27, &made);
        at += used;
        if (in_use > limit) { printf("FAIL limit %zu, in use %zu\n", limit, in_use); exit(1); }
        if (s == AER_MORE && at == len && !made) break;
    }
    aer_dec_free(d);
    if (in_use) { printf("FAIL %zu bytes leaked\n", in_use); exit(1); }
    return s;
}
int main(int argc, char **argv) {
    unsigned frames = argc > 1 ? (unsigned)atoi(argv[1]) : 1500;
    frame = calloc(1, (size_t)MOST << 24);
    sink = malloc((size_t)1 << 27);
    if (!frame || !sink) return 2;
    unsigned fits[2] = {0, 0};
    for (unsigned f = 0; f < frames; f++) {
        make();
        if (!kinds) {                                   /* LZA and BWT: the encoder's rule against what the decoder does with the default limit */
            aer_enc e = {.p = {.window_log = frame[5], .content_size = UNKNOWN}};
            int fit = bwt_fits(&e, frame + 7, len - 7);
            fits[fit]++;
            if (fit && decode((size_t)256 << 20, 1, 65536)) { printf("FAIL frame %u: fits, but is refused\n", f); return 1; }
        }
        size_t piece = f % 3 ? 65536 : len, lo = 0, hi = (size_t)1 << 30;
        while (hi - lo > 4096) {                        /* the least limit for one thread */
            size_t mid = lo + (hi - lo) / 2;
            aer_status s = decode(mid, 1, piece);
            if (s && s != AER_E_MEMORY_LIMIT) { printf("FAIL frame %u: %s\n", f, aer_strerror(s)); return 1; }
            if (s) lo = mid; else hi = mid;
        }
        static const int threads[] = {2, 3, 5, 10, 16};
        for (int i = 0; i < 5; i++)
            for (int more = 0; more < 3; more++)
                if (decode(hi + (size_t)more * 5000000, threads[i], piece)) {
                    printf("FAIL frame %u: %zu bytes suffice for 1 thread, not for %d\n", f, hi + (size_t)more * 5000000, threads[i]);
                    return 1;
                }
    }
    if (!fits[0] || !fits[1]) { printf("FAIL %u frames fit, %u do not\n", fits[1], fits[0]); return 1; }
    printf("limits: %u frames, no thread count needs more than one thread\n", frames);
    return 0;
}
