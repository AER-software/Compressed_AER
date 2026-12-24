#include "nib.h"

#define ROW(s) {0, T(s,1), T(s,2), T(s,3), T(s,4), T(s,5), T(s,6), T(s,7), T(s,8), T(s,9), T(s,10), T(s,11), T(s,12), T(s,13), T(s,14), T(s,15)}
#define T(s, i) ((i) <= (s) ? (i) * NIB_FLOOR : 32768 - (16 - (i)) * NIB_FLOOR)
const uint16_t nib_target[16][16] = {ROW(0), ROW(1), ROW(2), ROW(3), ROW(4), ROW(5), ROW(6), ROW(7),
                                     ROW(8), ROW(9), ROW(10), ROW(11), ROW(12), ROW(13), ROW(14), ROW(15)};

uint8_t *nib_flush(const nib_coder *k, uint8_t *limit, uint8_t *end) {
    uint32_t x[NIB_LANES];
    uint8_t *p = end;
    for (int i = 0; i < NIB_LANES; i++) x[i] = NIB_LOW;
    for (size_t i = k->n; i-- > 0;) {
        uint32_t f = k->rec[i].freq, c = k->rec[i].start;
        uint32_t *y = &x[c >> 15 | f >> 15 << 1], v = *y;
        f &= 32767;
        c &= 32767;
        if (v >= (uint64_t)f << (32 - NIB_BITS)) {
            if (p - limit < 2) return NULL;
            *--p = (uint8_t)(v >> 8);
            *--p = (uint8_t)v;
            v >>= 16;
        }
        *y = (v / f << NIB_BITS) + v % f + c;
    }
    if (p - limit < 4 * NIB_LANES) return NULL;
    for (int l = NIB_LANES; l-- > 0;) {
        p -= 4;
        for (int i = 0; i < 4; i++) p[i] = (uint8_t)(x[l] >> 8 * i);
    }
    return p;
}
