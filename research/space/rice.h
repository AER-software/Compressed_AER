/* S1: bit IO, reversible predictors and an adaptive Rice coder. Test-only C17 reference.
   An aer variant inspired by CCSDS 121; NOT bitstream compatible with it.

   Stream: 'R' | bits(1) | pred<<4|map<<2|Jidx (1) | LEB128 count | LEB128 stride | LEB128 row
           | blocks, MSB first | zero padding to a byte
   Block:  4-bit id. 0..13 = Rice k; 14 = run of all-zero-residual blocks, Elias gamma length;
           15 = raw block, the samples themselves in `bits` bits.
   The final block may be short; its length follows from count, so it costs no extra field. */
#ifndef SPACE_RICE_H
#define SPACE_RICE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- bits ---- */
typedef struct { uint8_t *p; size_t cap, n; uint32_t acc; unsigned fill; int err; } BitW;
typedef struct { const uint8_t *p; size_t n; uint64_t pos; int err; } BitR;

static inline void bw_put(BitW *w, uint32_t v, unsigned nb) { /* nb <= 32 */
    while (nb) {
        nb--;
        w->acc = w->acc << 1 | ((v >> nb) & 1u);
        if (++w->fill == 8) {
            if (w->n < w->cap) w->p[w->n++] = (uint8_t)w->acc; else w->err = 1;
            w->fill = 0; w->acc = 0;
        }
    }
}
static inline void bw_flush(BitW *w) { while (w->fill) bw_put(w, 0, 1); }
static inline unsigned br_bit(BitR *r) {
    if (r->pos >= (uint64_t)r->n * 8) { r->err = 1; return 0; }
    unsigned b = r->p[r->pos >> 3] >> (7 - (r->pos & 7)) & 1u;
    r->pos++;
    return b;
}
static inline uint32_t br_get(BitR *r, unsigned nb) {
    uint32_t v = 0;
    while (nb--) v = v << 1 | br_bit(r);
    return v;
}
static inline void bw_unary(BitW *w, uint32_t q) { while (q--) bw_put(w, 0, 1); bw_put(w, 1, 1); }
/* Stops at limit, at the end of input, or at the delimiter: bounded in every case. */
static inline uint32_t br_unary(BitR *r, uint32_t limit) {
    uint32_t q = 0;
    while (!br_bit(r)) if (r->err || ++q > limit) { r->err = 1; return 0; }
    return q;
}
static inline unsigned ilog2_u64(uint64_t v) { unsigned n = 0; while (v >>= 1) n++; return n; }

static inline size_t leb_put(uint8_t *p, uint64_t v) {
    size_t n = 0;
    while (v > 127) { p[n++] = (uint8_t)(v | 128); v >>= 7; }
    p[n++] = (uint8_t)v;
    return n;
}
static inline int leb_get(const uint8_t *p, size_t n, size_t *at, uint64_t *v) {
    *v = 0;
    for (unsigned s = 0; s < 56; s += 7) {
        if (*at >= n) return -1;
        uint8_t c = p[(*at)++];
        *v |= (uint64_t)(c & 127) << s;
        if (c < 128) return c == 0 && s ? -1 : 0; /* reject non-canonical forms */
    }
    return -1;
}

/* ---- prediction. Every predictor reads only already reconstructed samples. ---- */
enum { P_ZERO, P_PREV, P_CHAN, P_UP, P_LIN2, P_MED, P_COUNT };
static const char *const pred_name[] = {"zero", "prev", "chan", "up", "lin2", "med"};

static inline int32_t med3(int32_t a, int32_t b, int32_t c) { /* MED of left, above, upper-left */
    int32_t lo = a < b ? a : b, hi = a < b ? b : a;
    return c >= hi ? lo : c <= lo ? hi : a + b - c;
}
/* stride = samples between same-channel neighbours; row = samples to the line above.
   Missing left uses above, missing above uses left, neither gives 0. */
static inline int32_t predict(const uint16_t *x, size_t i, unsigned pred, size_t stride, size_t row,
                              int32_t max) {
    int hl = row ? i % row >= stride : i >= stride, hu = row && i >= row;
    switch (pred) {
    case P_PREV: return i ? x[i - 1] : 0;
    case P_CHAN: return i >= stride ? x[i - stride] : 0;
    case P_UP:   return hu ? x[i - row] : hl ? x[i - stride] : 0;
    case P_LIN2: {
        if (i < 2 * stride) return i >= stride ? x[i - stride] : 0;
        int32_t p = 2 * (int32_t)x[i - stride] - x[i - 2 * stride];
        return p < 0 ? 0 : p > max ? max : p;
    }
    case P_MED:
        if (hl && hu) return med3(x[i - stride], x[i - row], x[i - row - stride]);
        return hl ? x[i - stride] : hu ? x[i - row] : 0;
    default: return 0;
    }
}

/* ---- residual maps, each a bijection from legal samples given the prediction ---- */
enum { M_ZIGZAG, M_WRAP, M_BOUND, M_COUNT };
static const char *const map_name[] = {"zigzag", "wrap", "bounded"};

static inline uint32_t zz(int32_t e) { return e >= 0 ? 2u * (uint32_t)e : 2u * (uint32_t)(-e) - 1u; }
static inline int32_t unzz(uint32_t u) { return u & 1 ? -(int32_t)(u / 2) - 1 : (int32_t)(u / 2); }

static inline uint32_t map_res(int32_t x, int32_t p, unsigned bits, unsigned map) {
    int32_t e = x - p, m = (int32_t)1 << bits;
    if (map == M_WRAP) { /* centred residue in [-m/2, m/2) */
        if (e >= m / 2) e -= m; else if (e < -m / 2) e += m;
        return zz(e);
    }
    if (map == M_BOUND) { /* 121.0-B-3 section 4.4 shape: always below 2^bits */
        int32_t t = p < m - 1 - p ? p : m - 1 - p, a = e < 0 ? -e : e;
        return a <= t ? zz(e) : (uint32_t)(t + a);
    }
    return zz(e);
}
/* Returns -1 for a code no encoder can produce. */
static inline int32_t unmap_res(uint32_t u, int32_t p, unsigned bits, unsigned map) {
    int32_t m = (int32_t)1 << bits, x;
    if (map == M_BOUND) {
        int32_t t = p < m - 1 - p ? p : m - 1 - p;
        if (u >= (uint32_t)m) return -1;
        if (u <= 2u * (uint32_t)t) x = p + unzz(u);
        else x = p <= m - 1 - p ? p + ((int32_t)u - t) : p - ((int32_t)u - t);
    } else {
        if (u >= (map == M_WRAP ? 1u : 2u) * (uint32_t)m) return -1;
        x = p + unzz(u);
        if (map == M_WRAP) { if (x < 0) x += m; else if (x >= m) x -= m; }
    }
    return x < 0 || x >= m ? -1 : x;
}
static inline uint32_t map_max(unsigned bits, unsigned map) {
    return ((uint32_t)1 << (bits + (map == M_ZIGZAG))) - 1;
}

/* ---- coder ---- */
#define RICE_KMAX 13u
enum { ID_ZERO = 14, ID_RAW = 15 };
typedef struct { unsigned bits, pred, map, jidx; size_t stride, row; } RiceCfg;
typedef struct { uint64_t blocks[16]; } RiceStat; /* blocks per mode id */

/* Exact payload bits L(k) = n(1+k) + sum floor(u_i/2^k), or `stop` once it cannot beat it. */
static inline uint64_t rice_len(const uint32_t *u, size_t n, unsigned k, uint64_t stop) {
    uint64_t s = (uint64_t)n * (1 + k);
    for (size_t i = 0; i < n; i++) {
        if (s >= stop) return stop;
        s += u[i] >> k; /* n <= 64 and u < 2^17, so s < 2^24: no overflow */
    }
    return s < stop ? s : stop;
}
/* Raw is always available, so blocks cost <= 4 + n*bits; 32 covers the header. */
static inline size_t rice_bound(size_t n, unsigned bits, unsigned jidx) {
    size_t j = (size_t)8 << jidx, blocks = n / j + (n % j != 0);
    return 32 + (n / 8 + 1) * bits + blocks / 2 + 1;
}
static inline int rice_cfg_ok(const RiceCfg *c, uint64_t n) {
    if (c->bits < 1 || c->bits > 16 || c->pred >= P_COUNT || c->map >= M_COUNT || c->jidx > 3) return 0;
    if (c->stride < 1 || c->stride > n + 1) return 0;
    if ((c->pred == P_UP || c->pred == P_MED) && (c->row < 1 || c->stride > c->row)) return 0;
    return c->row <= n + 1;
}
/* Returns bytes written, or 0 on bad arguments, an out-of-range sample or a full buffer. */
static inline size_t rice_encode(const uint16_t *x, size_t n, const RiceCfg *c, uint8_t *out,
                                 size_t cap, RiceStat *st) {
    if (!rice_cfg_ok(c, n) || cap < 32) return 0;
    size_t h = 0, J = (size_t)8 << c->jidx;
    out[h++] = 'R'; out[h++] = (uint8_t)c->bits;
    out[h++] = (uint8_t)(c->pred << 4 | c->map << 2 | c->jidx);
    h += leb_put(out + h, n); h += leb_put(out + h, c->stride); h += leb_put(out + h, c->row);
    BitW w = {.p = out, .cap = cap, .n = h};
    const int32_t max = (int32_t)(((uint32_t)1 << c->bits) - 1);
    unsigned kmax = c->bits < RICE_KMAX ? c->bits : RICE_KMAX;
    uint32_t u[64];
    uint64_t run = 0;
    for (size_t i = 0; i <= n; i += J) {
        size_t m = n - i < J ? n - i : J;
        int zero = m > 0;
        for (size_t j = 0; j < m; j++) {
            if (x[i + j] > max) return 0;
            u[j] = map_res(x[i + j], predict(x, i + j, c->pred, c->stride, c->row, max), c->bits, c->map);
            if (u[j]) zero = 0;
        }
        if (zero) { run++; if (st) st->blocks[ID_ZERO]++; if (n - i > J) continue; }
        if (run) {
            unsigned l = ilog2_u64(run);
            bw_put(&w, ID_ZERO, 4); bw_unary(&w, l); bw_put(&w, (uint32_t)(run - ((uint64_t)1 << l)), l);
            run = 0;
        }
        if (!m || zero) break;
        uint64_t best = (uint64_t)m * c->bits; /* tie break: raw, then the smallest k */
        unsigned id = ID_RAW;
        for (unsigned k = 0; k <= kmax; k++) {
            uint64_t s = rice_len(u, m, k, best);
            if (s < best) { best = s; id = k; }
        }
        bw_put(&w, id, 4);
        if (st) st->blocks[id]++;
        for (size_t j = 0; j < m; j++) {
            if (id == ID_RAW) bw_put(&w, x[i + j], c->bits);
            else { bw_unary(&w, u[j] >> id); bw_put(&w, u[j], id); }
        }
        if (n - i <= J) break;
    }
    bw_flush(&w);
    return w.err ? 0 : w.n;
}
/* Header first: lets the caller refuse `count` before allocating. Returns header size or 0. */
static inline size_t rice_header(const uint8_t *p, size_t n, RiceCfg *c, uint64_t *count) {
    size_t at = 3; uint64_t s, r;
    if (n < 6 || p[0] != 'R') return 0;
    c->bits = p[1]; c->pred = p[2] >> 4; c->map = p[2] >> 2 & 3; c->jidx = p[2] & 3;
    if (leb_get(p, n, &at, count) || leb_get(p, n, &at, &s) || leb_get(p, n, &at, &r)) return 0;
    if (*count > SIZE_MAX / 4) return 0;
    c->stride = (size_t)s; c->row = (size_t)r;
    return rice_cfg_ok(c, *count) ? at : 0;
}
/* 0 on success. Requires every byte consumed and zero padding. */
static inline int rice_decode(const uint8_t *p, size_t n, uint16_t *x, size_t cap) {
    RiceCfg c; uint64_t count;
    size_t h = rice_header(p, n, &c, &count);
    if (!h || count > cap) return -1;
    BitR r = {.p = p, .n = n, .pos = (uint64_t)h * 8};
    const size_t J = (size_t)8 << c.jidx;
    const int32_t max = (int32_t)(((uint32_t)1 << c.bits) - 1);
    const uint32_t umax = map_max(c.bits, c.map);
    unsigned kmax = c.bits < RICE_KMAX ? c.bits : RICE_KMAX;
    size_t i = 0;
    while (i < count) {
        unsigned id = br_get(&r, 4);
        size_t m = count - i < J ? (size_t)count - i : J;
        if (r.err || (id > kmax && id < ID_ZERO)) return -1;
        if (id == ID_ZERO) {
            unsigned l = br_unary(&r, 31);
            uint64_t run = ((uint64_t)1 << l) + br_get(&r, l), left = (count - i + J - 1) / J;
            if (r.err || run > left) return -1;
            m = run == left ? (size_t)count - i : (size_t)run * J;
        }
        for (size_t e = i + m; i < e; i++) {
            if (id == ID_RAW) { x[i] = (uint16_t)br_get(&r, c.bits); if (r.err) return -1; continue; }
            uint32_t u = 0;
            if (id != ID_ZERO) { u = br_unary(&r, umax >> id) << id; u |= br_get(&r, id); }
            int32_t v = unmap_res(u, predict(x, i, c.pred, c.stride, c.row, max), c.bits, c.map);
            if (r.err || v < 0) return -1;
            x[i] = (uint16_t)v;
        }
    }
    while (r.pos & 7) if (br_bit(&r)) return -1;
    return r.pos == (uint64_t)n * 8 ? 0 : -1;
}
#endif
