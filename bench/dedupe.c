/* Long-range dedupe as a separate, reversible stage, for bench/INTERACTIONS.md. Test-only C17.
   dedupe enc MINLEN < in > out | dedupe dec < in > out
   Uses worker G's anchor finder (research/structure/proto/anchor.h). Output: LEB128 raw size, anchor count, then per anchor
   (gap since the previous anchor's end, distance dst-src, length), then all bytes not covered by an anchor.
   shortcut: whole input in memory and 32-bit positions, upgrade past 1 GiB. */
#include "../research/structure/proto/anchor.h"

static uint8_t *o; static size_t on, ocap;
static void put(const uint8_t *p, size_t n) {
    if (on + n > ocap) { ocap = 2 * (on + n) + 64; if (!(o = realloc(o, ocap))) die("oom"); }
    if (n) memcpy(o + on, p, n);
    on += n;
}
static void leb(uint64_t v) { do { uint8_t c = (uint8_t)(v & 127); if (v >>= 7) c |= 128; put(&c, 1); } while (v); }
static uint64_t unleb(const uint8_t *z, size_t n, size_t *at) {
    uint64_t v = 0;
    for (int s = 0; s < 35; s += 7) { if (*at >= n) die("truncated"); uint8_t c = z[(*at)++]; v |= (uint64_t)(c & 127) << s; if (c < 128) return v; }
    die("bad number"); return 0;
}
int main(int ac, char **av) {
    uint8_t *b = NULL; size_t n = 0, cap = 0, k;
    do { if (n == cap) { cap = cap ? 2 * cap : 1 << 20; if (!(b = realloc(b, cap))) die("oom"); } n += k = fread(b + n, 1, cap - n, stdin); } while (k);
    if (ferror(stdin) || n > (size_t)1 << 30) die("input");
    if (ac == 3 && !strcmp(av[1], "enc")) {
        size_t c = 0, at = 0; Anchor *a = find_anchors(b, n, (uint32_t)atoi(av[2]), &c);
        leb(n); leb(c);
        for (size_t i = 0; i < c; i++) { leb(a[i].dst - at); leb(a[i].dst - a[i].src); leb(a[i].len); at = a[i].dst + a[i].len; }
        at = 0;
        for (size_t i = 0; i < c; i++) { put(b + at, a[i].dst - at); at = a[i].dst + a[i].len; }
        put(b + at, n - at);
    } else if (ac == 2 && !strcmp(av[1], "dec")) {
        size_t at = 0; uint64_t raw = unleb(b, n, &at), c = unleb(b, n, &at);
        if (raw > (size_t)1 << 30 || c > n) die("bad header");
        uint64_t *t = xalloc((size_t)c * 24 + 1);
        for (size_t i = 0; i < 3 * c; i++) t[i] = unleb(b, n, &at);
        for (size_t i = 0; i < c; i++) {
            uint64_t gap = t[3 * i], d = t[3 * i + 1], l = t[3 * i + 2];
            if (gap > n - at || gap > raw - on) die("bad gap");
            put(b + at, (size_t)gap); at += (size_t)gap;
            if (!d || d > on || l > raw - on) die("bad anchor");
            for (; l; l--) { uint8_t q = o[on - d]; put(&q, 1); }
        }
        if (n - at != raw - on) die("bad size");
        put(b + at, n - at);
    } else { fputs("usage: dedupe enc MINLEN | dedupe dec\n", stderr); return 2; }
    if (fwrite(o, 1, on, stdout) != on || fflush(stdout)) die("write");
    return 0;
}
