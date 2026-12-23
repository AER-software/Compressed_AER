/* Frames the public encoder never makes: any mix of RAW/RUN/LZ/CM blocks and RESETs, every cfg and thr, LZ parses
   drawn at random (repeat offsets, overlaps, distances exactly at the limit). The valid frame must decode to the
   content with src/ and reference/. Then mutated copies: both decoders must agree on accept/reject and on content.
   usage: mix CASES SEED MUTATIONS [MAXCM (largest table code, default 3) [NOCM]]   Build with sanitizers. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aer.h"
#include "internal.h"
#include "entropy/cm.h"
#include "lz/lz.h"
#define XXH_INLINE_ALL
#include "xxhash.h"
#include "ref_shim.h"
#include "gen.h"

static uint64_t id; static const uint8_t *cur; static size_t cur_len;
static void dump(void) { FILE *f = fopen("mix-fail.aer", "wb"); if (f) { fwrite(cur, 1, cur_len, f); fclose(f); } }
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s (case %llu, frame in mix-fail.aer)\n", __FILE__, __LINE__, #c, (unsigned long long)id); dump(); exit(1); } } while (0)

static size_t vi(uint8_t *p, uint64_t v) { size_t n = 0; while (v > 127) { p[n++] = (uint8_t)(v | 128); v >>= 7; } p[n++] = (uint8_t)v; return n; }

/* x[a..b) written from a random parse; returns the number of sequences */
static uint32_t random_parse(uint8_t *x, uint32_t lo, uint32_t a, uint32_t b, lz_seq *q) {
    uint32_t r[3] = {1, 4, 8}, i = a, k = 0;
    int sparse = rnd(3) == 0;
    while (b - i >= 3 && rnd(400)) {
        uint32_t ll = rnd(3) ? rnd(4) : rlog(10), room = b - i;
        if (ll > room - 3) ll = room - 3;
        for (uint32_t j = 0; j < ll; j++) x[i + j] = (uint8_t)(sparse ? 'x' : rnd(256));
        uint32_t p = i + ll, hist = p - lo, v, d;
        if (!hist) { x[p] = 7; p++; ll++; hist = 1; if (b - p < 3) return k; }
        room = b - p;
        uint32_t ml = 3 + (rnd(3) ? rnd(20) : rlog(14));
        if (ml > room) ml = room;
        v = rnd(3);
        d = r[v];
        if (rnd(2) || d > hist) {
            switch (rnd(4)) {
            case 0: d = hist; break;                     /* as far as allowed */
            case 1: d = 1 + rnd(hist < 20 ? hist : 20); break;
            case 2: d = 1 + rlog(24) % hist; break;
            default: d = 1 + rnd(hist);
            }
            v = d + 2;
        }
        q[k++] = (lz_seq){ll, ml, v};
        lz_use_offset(r, v);
        for (uint32_t j = 0; j < ml; j++) x[p + j] = x[p + j - d];
        i = p + ml;
    }
    for (; i < b; i++) x[i] = (uint8_t)rnd(256);
    return k;
}

static aer_status dec(const uint8_t *y, size_t n, uint64_t limit, uint8_t **out, size_t *out_n, size_t *used) {
    aer_limits l; aer_limits_init(&l); l.max_output = limit; l.max_memory = SIZE_MAX;
    aer_dec *d; aer_status s; size_t i = 0, o = 0, u, m; uint32_t cl = 1u << rnd(20); int fin = 0;
    if (cl < n / 64) cl = (uint32_t)(n / 64) + 1;
    if (cl < limit / 64) cl = (uint32_t)(limit / 64) + 1;
    uint8_t *z = malloc(limit + 1);
    CHECK(aer_dec_new(&d, &l) == AER_OK);
    for (;;) {
        size_t a = rnd(cl + 1), b = rnd(cl + 1);
        if (a > n - i) a = n - i;
        if (b > limit - o) b = limit - o;
        uint8_t *in = malloc(a ? a : 1), *to = malloc(b ? b : 1);     /* exact sizes for ASan */
        memcpy(in, y + i, a);
        s = aer_dec_update(d, in, a, &u, to, b, &m);
        CHECK(u <= a && m <= b);
        memcpy(z + o, to, m); free(in); free(to);
        i += u; o += m;
        if (s != AER_MORE) break;
        if (i == n && !m && (b || o == limit)) {   /* no room left is no reason to wait */ s = aer_dec_finish(d); fin = 1; break; }
    }
    if (s < 0 && !fin) {   /* a TRUNCATED from finish is not sticky: reported in PHASE1.md */
        size_t u2, m2; uint8_t t[4]; CHECK(aer_dec_update(d, y, 1, &u2, t, 4, &m2) == s && !u2 && !m2 && aer_dec_finish(d) == s); }
    aer_dec_free(d);
    *out = z; *out_n = o; *used = i;
    return s;
}

int main(int argc, char **argv) {
    uint64_t cases = strtoull(argv[1], NULL, 10), s0 = strtoull(argv[2], NULL, 10), hist[2][16] = {{0}}, types[4] = {0}, muts = 0;
    int nm = atoi(argv[3]); uint32_t maxcm = argc > 4 ? (uint32_t)atoi(argv[4]) : 3; int nocm = argc > 5;
    static const aer_allocator A = {0};
    for (uint64_t c = 0; c < cases; c++) {
        id = s0 + c; rs = id * 0x9E3779B97F4A7C15u | 1; for (int i = 0; i < 9; i++) rnd(2);
        unsigned wlog = 10 + rnd(rnd(4) ? 4 : 8);
        uint32_t W = 1u << wlog, nb = 1 + rnd(rnd(3) ? 12 : 60), at = 0, origin = 0, cap = 0;
        uint32_t *bl = malloc(nb * sizeof *bl);
        for (uint32_t i = 0; i < nb; i++) { uint32_t v = rnd(3) ? rnd(W < 6000 ? W : 6000) + 1 : 1 + rlog(wlog); if (!rnd(6)) v = W; if (v > W) v = W; bl[i] = v; cap += v; }
        uint8_t *x = malloc(cap), *y = malloc(cap + 10 * nb + 64), *scr = malloc(W + 1);
        lz_seq *q = malloc((W / 3 + 2) * sizeof *q);
        size_t *where = malloc(nb * sizeof *where);       /* start of every block in y */
        generate(x, cap, W);
        aer_lz *lz = aer_lz_new(&A, 1 + (int)rnd(9), wlog); aer_cm *cm = NULL; int live = 0; unsigned cfg = 0; int64_t born = -65536;
        int size = (int)rnd(2), sum = (int)rnd(2), lzdirty = 0;
        size_t n = 0;
        memcpy(y, "AER\1", 4); y[4] = (uint8_t)(size | sum << 1); y[5] = (uint8_t)wlog; n = 6;
        if (size) n += vi(y + n, cap);
        y[n] = (uint8_t)XXH64(y, n, 0); n++;
        size_t head = n;
        for (uint32_t i = 0; i < nb; i++) {
            uint32_t a = at, b = at + bl[i], raw = bl[i]; int reset = i == 0 || !rnd(8);
            if (reset) { origin = a; live = 0; aer_lz_reset(lz); lzdirty = 0; }
            uint32_t lo = a - origin > W ? a - W : origin;
            uint8_t *p = malloc(raw); size_t k = 0; unsigned type = 0;
            uint32_t pick = rnd(nocm ? 5 : 9);
            if (pick == 1) { memset(x + a, x[a], raw); type = 1; }
            else if (pick == 2 && !lzdirty) { k = aer_lz_encode(lz, x, lo, a, b, p, raw - 1); type = 2; }
            else if (pick == 3 || pick == 4 || pick == 2) {
                uint32_t ns = random_parse(x, lo, a, b, q);
                k = lz_emit(x + a, raw, q, ns, scr, p, raw - 1); type = 2;
            } else if (pick > 4 && (live || (int64_t)a - born >= 65536)) {      /* FORMAT 2: restart distance */
                if (!live) born = a;
                if (!live) { aer_cm_free(cm); cfg = rnd(maxcm + 1) | rnd(4) << 4; cm = aer_cm_new(&A, cfg); live = 1; }
                aer_cm_threshold(cm, rnd(4) ? rnd(256) : rnd(2) * 255);
                k = aer_cm_encode(cm, x, lo, a, b, p, raw - 1); type = 3;
                if (!k) live = -1;                        /* out of step: no CM until the next RESET */
            }
            (void)lzdirty;
            if (live == -1 && type == 3) type = 0;
            if (live == -1) { live = 0; nocm |= 2; }      /* forbid CM for the rest of this case unless RESET */
            if (type >= 2 && !k) type = 0;
            where[i] = n;
            y[n++] = (uint8_t)(type | (reset ? 8 : 0) | (i == nb - 1 ? 128 : 0));
            n += vi(y + n, raw);
            if (type >= 2) { n += vi(y + n, k); memcpy(y + n, p, k); n += k; }
            else if (type == 1) y[n++] = x[a];
            else { memcpy(y + n, x + a, raw); n += raw; }
            types[type]++; free(p); at = b;
            if (nocm & 2) {                               /* the next block must RESET before CM is used again */
                nocm &= ~2;
                if (i + 1 < nb) { /* simplest: end the frame here */ y[where[i]] |= 128; nb = i + 1; break; }
            }
        }
        uint32_t total = at;
        if (size && total != cap) {                       /* frame was cut short: rebuild the header */
            uint8_t h[24]; size_t hn = 6; memcpy(h, y, 6); hn += vi(h + 6, total); h[hn] = (uint8_t)XXH64(h, hn, 0); hn++;
            memmove(y + hn, y + head, n - head); memcpy(y, h, hn); n = n - head + hn;
            for (uint32_t i = 0; i < nb; i++) where[i] = where[i] - head + hn;
            head = hn;
        }
        if (sum) { uint32_t s = (uint32_t)XXH64(x, total, 0); for (int i = 0; i < 4; i++) y[n++] = (uint8_t)(s >> 8 * i); }
        uint8_t *z, *r; size_t zn, rn, zu, ru;
        cur = y; cur_len = n;
        aer_status s = dec(y, n, total, &z, &zn, &zu);
        CHECK(s == AER_OK && zn == total && zu == n && !memcmp(z, x, total)); free(z);
        int e = ref_decode(y, n, total, &r, &rn, &ru);
        CHECK(e == 0 && rn == total && ru == n && (!rn || !memcmp(r, x, total))); free(r);

        uint8_t *m = malloc(n + 64);
        for (int j = 0; j < nm; j++) {
            size_t mn = n; memcpy(m, y, n); cur = m; muts++;
            for (uint32_t k = 1 + rnd(3); k; k--) {
                size_t w = where[rnd(nb)], p = head + rnd((uint32_t)(mn - head));
                switch (rnd(9)) {
                case 0: m[p] ^= (uint8_t)(1u << rnd(8)); break;
                case 1: m[p] = (uint8_t)rnd(256); break;
                case 2: if (w < mn) m[w] ^= (uint8_t)(1u << rnd(8)); break;                  /* tag */
                case 3: if (w + 1 < mn) m[w + 1] = (uint8_t)(m[w + 1] + rnd(5) - 2); break;  /* raw_len */
                case 4: { size_t t = w + 1; while (t < mn && m[t] & 128) t++; t += 1 + rnd(12); if (t < mn) m[t] = (uint8_t)rnd(256); break; } /* comp_len, cfg, thr, nseq, nlit, modes, tables */
                case 5: if (mn - p > 9) { size_t l = 1 + rnd(8); memmove(m + p, m + p + l, mn - p - l); mn -= l; } break;
                case 6: if (mn + 8 < n + 64) { size_t l = 1 + rnd(8); memmove(m + p + l, m + p, mn - p); for (size_t t = 0; t < l; t++) m[p + t] = (uint8_t)rnd(256); mn += l; } break;
                case 7: { size_t t = w + 1; while (t < mn && m[t] & 128) t++; if (++t < mn) m[t] = (uint8_t)(m[t] + rnd(5) - 2); break; }
                default: m[5] = (uint8_t)(10 + rnd(9)); { size_t t = 6; if (m[4] & 1) { while (m[t] & 128) t++; t++; } m[t] = (uint8_t)XXH64(m, t, 0); }   /* other window */
                }
            }
            if (rnd(2) && m[4] & 2) { m[4] ^= 2; mn -= 4; size_t t = 6; if (m[4] & 1) { while (m[t] & 128) t++; t++; } m[t] = (uint8_t)XXH64(m, t, 0); }
            cur_len = mn;
            uint64_t lim = rnd(4) ? total + 100000 : rnd(total + 1);
            s = dec(m, mn, lim, &z, &zn, &zu);
            e = ref_decode(m, mn, lim, &r, &rn, &ru);
            CHECK((s == AER_OK) == (e == 0));
            if (!e) CHECK(zn == rn && zu == ru && (!zn || !memcmp(z, r, zn)));
            CHECK(zn <= lim);
            hist[0][-s]++; hist[1][-e < 16 ? -e : 15]++;
            free(z); free(r);
        }
        free(m); aer_lz_free(lz); aer_cm_free(cm); free(bl); free(x); free(y); free(scr); free(q); free(where);
    }
    printf("ok: %llu frames (raw %llu run %llu lz %llu cm %llu blocks), %llu mutants\n  src: OK %llu TRUNC %llu CORRUPT %llu SUM %llu UNSUP %llu LIMIT %llu\n  ref: OK %llu TRUNC %llu CORRUPT %llu SUM %llu UNSUP %llu LIMIT %llu\n",
        (unsigned long long)cases, (unsigned long long)types[0], (unsigned long long)types[1], (unsigned long long)types[2], (unsigned long long)types[3], (unsigned long long)muts,
        (unsigned long long)hist[0][0], (unsigned long long)hist[0][1], (unsigned long long)hist[0][2], (unsigned long long)hist[0][3], (unsigned long long)hist[0][4], (unsigned long long)hist[0][5],
        (unsigned long long)hist[1][0], (unsigned long long)hist[1][1], (unsigned long long)hist[1][2], (unsigned long long)hist[1][3], (unsigned long long)hist[1][4], (unsigned long long)hist[1][5]);
    return 0;
}
