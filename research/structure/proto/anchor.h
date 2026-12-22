/* Stage 1: anchors in already reconstructed history.
 * A 32-byte Rabin-Karp hash selects positions with hash % 8 == 0 (content-defined, so equal content is
 * sampled equally at any alignment). Sampled positions are looked up and inserted in a 2^22-entry table (16 MiB,
 * fixed). A hit is verified byte by byte, then extended both ways; it never reaches behind the previous
 * anchor's end nor beyond the input. src < dst always holds, so a reference can only point backwards. */
#ifndef G_ANCHOR_H
#define G_ANCHOR_H
#include "rc.h"
typedef struct { uint32_t dst, src, len; } Anchor;
enum { AW = 32, ABITS = 22 };
static Anchor *find_anchors(const uint8_t *b, size_t n, uint32_t minlen, size_t *count) {
    const uint64_t M = 0x9E3779B97F4A7C15u; uint64_t h = 0, out = 1;
    uint32_t *t = xalloc((size_t)4 << ABITS); size_t cap = 1024, k = 0, done = 0; Anchor *a = xalloc(cap * sizeof *a);
    for (int i = 0; i < AW; i++) out *= M;
    for (size_t i = 0; i < n; i++) {
        h = h * M + b[i] + 1;
        if (i >= AW) h -= out * (b[i - AW] + 1u);
        if (i < AW - 1) continue;
        uint64_t x = h ^ h >> 29; x *= 0xBF58476D1CE4E5B9u;
        if (x >> 61) continue;
        uint32_t *e = &t[(x << 3) >> (64 - ABITS)], c = *e; *e = (uint32_t)i + 1;
        if (i < done || !c--) continue;                      /* c = old index of the window's last byte */
        size_t back = 0, fwd = 0;
        while (i - back >= done && c + 1 > back && b[i - back] == b[c - back]) { if (i == back) { back++; break; } back++; }
        if (back < AW) continue;
        while (i + 1 + fwd < n && b[i + 1 + fwd] == b[c + 1 + fwd]) fwd++;
        if (back + fwd < minlen) continue;
        if (k == cap) { a = realloc(a, (cap *= 2) * sizeof *a); if (!a) die("oom"); }
        a[k].dst = (uint32_t)(i + 1 - back); a[k].src = (uint32_t)(c + 1 - back); a[k++].len = (uint32_t)(back + fwd);
        done = i + 1 + fwd;
    }
    free(t); *count = k; return a;
}
#endif
