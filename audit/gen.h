/* Content generators aimed at match finders, window edges and the line/word model. */
#include <stdint.h>
#include <string.h>
static uint64_t rs = 88172645463325252u;
static inline uint32_t rnd(uint32_t below) {
    rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
    return below ? (uint32_t)((rs >> 32) * below >> 32) : 0;
}
static inline uint32_t rlog(uint32_t maxlog) { return rnd(1u << rnd(maxlog + 1)); }     /* log-uniform */

/* Appends segments of random kinds. far: a distance near which copies are concentrated (window edge). */
static void generate(uint8_t *x, size_t n, size_t far) {
    static const char *const words[] = {"error", "warning: ", "return ", "int ", "uint32_t ", "{\n    ", "}\n", "\"key\": ", "2026-12-",
        "/usr/lib/", "foo_bar", "\t", "    ", "== ", "\r\n", ", ", "0x", "\n", "\n\n", "\x1b[0m", "\xc3\xa9"};
    size_t i = 0;
    uint32_t alpha = 2 + rnd(6);
    while (i < n) {
        size_t len = 1 + rlog(rnd(4) ? 12 : 17);
        if (len > n - i) len = n - i;
        switch (rnd(11)) {
        case 0: while (len--) x[i++] = (uint8_t)rnd(256); break;
        case 1: while (len--) x[i++] = (uint8_t)('a' + rnd(alpha)); break;
        case 2: { uint8_t c = (uint8_t)rnd(256); while (len--) x[i++] = c; break; }
        case 3: { size_t p = 1 + rlog(10); while (len--) { x[i] = i >= p ? x[i - p] : (uint8_t)rnd(256); i++; } break; }
        case 4: case 5: {                        /* copy from anywhere, with sparse changes */
            if (!i) { x[i++] = 0; break; }
            size_t d = 1 + (size_t)(rnd(2) ? rlog(30) : rnd((uint32_t)i)) % i;
            uint32_t mut = rnd(3) ? 0 : 1 + rlog(9);
            while (len--) { x[i] = x[i - d]; if (mut && !rnd(mut)) x[i] ^= (uint8_t)(1 + rnd(255)); i++; }
            break; }
        case 6: case 7: {                        /* copy whose distance crosses the window edge */
            size_t d = far + 64 - rnd(129);
            if (rnd(4) == 0) d = far + rnd((uint32_t)far / 4 + 1);
            if (d == 0 || d > i) { x[i++] = (uint8_t)rnd(256); break; }
            while (len--) { x[i] = x[i - d]; i++; }
            break; }
        case 8: case 9:
            while (len > 0) {
                const char *w = words[rnd(sizeof words / sizeof *words)];
                size_t k = strlen(w); if (k > len) k = len;
                memcpy(x + i, w, k); i += k; len -= k;
                if (len && !rnd(4)) { x[i++] = (uint8_t)('0' + rnd(10)); len--; }
            }
            break;
        default: {                               /* near-identical strings: many equal prefixes for the tree */
            uint8_t t[600]; size_t k = 20 + rnd(580);
            for (size_t j = 0; j < k; j++) t[j] = (uint8_t)('a' + rnd(2));
            while (len) { size_t m = k < len ? k : len; memcpy(x + i, t, m); if (rnd(2)) x[i + rnd((uint32_t)m)] ^= 1; i += m; len -= m; }
        } }
    }
}
