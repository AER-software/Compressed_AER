/* Adaptive binary range coder shared by the worker G prototypes. One code path for both directions:
 * rc_bit() codes `bit` when encoding and returns the decoded bit when decoding.
 * Probabilities are P(bit=1) in 1..65535 out of 65536. Carry propagation as in the LZMA range coder idea. */
#ifndef G_RC_H
#define G_RC_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef struct { uint8_t *b; size_t n, cap; uint64_t low, pend; uint32_t range, code; uint8_t cache; int dec, first; double *acct; } Rc;

static void die(const char *m) { fprintf(stderr, "error: %s\n", m); exit(1); }
static void *xalloc(size_t n) { void *p = calloc(1, n ? n : 1); if (!p) die("out of memory"); return p; }
static void rc_out(Rc *r, uint8_t c) {
    if (r->n == r->cap) { r->cap = r->cap ? r->cap * 2 : 1 << 16; r->b = realloc(r->b, r->cap); if (!r->b) die("oom"); }
    r->b[r->n++] = c;
}
static uint8_t rc_in(Rc *r) { return r->n < r->cap ? r->b[r->n++] : (r->n++, 0); }
static void rc_shift(Rc *r) {
    if (r->low < 0xFF000000u || r->low >> 32) {
        if (!r->first) rc_out(r, (uint8_t)(r->cache + (r->low >> 32)));
        r->first = 0;
        for (; r->pend; r->pend--) rc_out(r, (uint8_t)(0xFF + (r->low >> 32)));
        r->cache = (uint8_t)(r->low >> 24);
    } else r->pend++;
    r->low = (r->low << 8) & 0xFFFFFFFFu;
}
static void rc_enc_init(Rc *r) { memset(r, 0, sizeof *r); r->range = 0xFFFFFFFFu; r->first = 1; }
static void rc_enc_end(Rc *r) { for (int i = 0; i < 5; i++) rc_shift(r); }
static void rc_dec_init(Rc *r, uint8_t *b, size_t n) {
    memset(r, 0, sizeof *r); r->b = b; r->cap = n; r->dec = 1; r->range = 0xFFFFFFFFu;
    for (int i = 0; i < 4; i++) r->code = r->code << 8 | rc_in(r);
}
static int rc_bit(Rc *r, int bit, uint32_t p1) {
    uint32_t bound = (uint32_t)(((uint64_t)r->range * p1) >> 16);
    if (r->dec) {
        bit = r->code < bound;
        if (bit) r->range = bound; else { r->code -= bound; r->range -= bound; }
        while (r->range < 1u << 24) { r->range <<= 8; r->code = r->code << 8 | rc_in(r); }
    } else {
        if (r->acct) *r->acct += -log2((bit ? p1 : 65536 - p1) / 65536.0);
        if (bit) r->range = bound; else { r->low += bound; r->range -= bound; }
        while (r->range < 1u << 24) { r->range <<= 8; rc_shift(r); }
    }
    return bit;
}
static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) die(p);
    fseek(f, 0, SEEK_END); long s = ftell(f); rewind(f);
    uint8_t *b = xalloc((size_t)s + 64); if (fread(b, 1, (size_t)s, f) != (size_t)s) die("read");
    fclose(f); *n = (size_t)s; return b;
}
static void spit(const char *p, const uint8_t *b, size_t n) {
    FILE *f = fopen(p, "wb"); if (!f || fwrite(b, 1, n, f) != n || fclose(f)) die(p);
}
#endif
