/* S2 for developer data: reversible lane splitting in front of a byte compressor. Test-only C17.
   A token is a maximal run of [0-9A-Za-z] or bytes >= 128 (possibly empty); every other byte is a
   delimiter. A file is always token (delimiter token)*, so the transform is total: no escapes needed.
   Output: mode byte | LEB128 lengths of the delimiter stream and each lane | delimiters | lanes.
   Lane content: tokens ended by LF. With prediction, 01 = same as the previous token of the lane;
   02 d / 03 d = previous number plus / minus d, same width (keeps leading zeros).
   Lane: field ordinal (saturating at 255) or a hash of the previous non-empty token on the line (key).
   lanes enc MODE < in > out | lanes dec < in > out | lanes stat < in | lanes selftest
   MODE 0 raw 1 ordinal 2 ordinal+pred 3 key 4 key+pred 5 digit columns 6 digit columns+pred (S0, no size cap) */
#include "rice.h"
#include <stdio.h>
#define LN 256
static void die(const char *s) { fprintf(stderr, "lanes: %s\n", s); exit(1); }
typedef struct { uint8_t *p; size_t n, cap; } Buf;
static void putb(Buf *b, const void *s, size_t n) {
    if (b->n + n > b->cap) { b->cap = 2 * (b->n + n) + 64; b->p = realloc(b->p, b->cap); if (!b->p) die("memory"); }
    if (n) memcpy(b->p + b->n, s, n);
    b->n += n;
}
static int tok(uint8_t c) { return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z') || c >= 128; }
typedef struct { size_t at; uint32_t n; } Prev; /* previous token of each lane, as a slice of the raw data */
typedef struct { unsigned f; uint32_t key; } Pos;
static unsigned lane_of(const Pos *p, int key) { return key ? p->key : p->f; }
static void advance(Pos *p, const uint8_t *t, size_t n, uint8_t delim) {
    if (n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; i++) h = (h ^ t[i]) * 16777619u; p->key = (h >> 24 ^ h >> 9) & (LN - 1); }
    p->f = p->f < LN - 1 ? p->f + 1 : p->f; if (delim == '\n') { p->f = 0; p->key = 0; }
}
static int number(const uint8_t *t, size_t n, uint64_t *v) {
    if (!n || n > 18) return 0;
    *v = 0; for (size_t i = 0; i < n; i++) { if (t[i] < '0' || t[i] > '9') return 0; *v = *v * 10 + (uint64_t)(t[i] - '0'); } return 1;
}
static size_t hits, tokens;
static void enc_lanes(const uint8_t *x, size_t n, int mode, Buf *o) {
    int key = mode >= 3, pred = !(mode & 1); static Buf l[LN + 1]; Prev pv[LN] = {{0, 0}}; Pos p = {0, 0};
    for (int i = 0; i <= LN; i++) l[i].n = 0;
    hits = tokens = 0;
    for (size_t i = 0;;) {
        size_t s = i; while (i < n && tok(x[i])) i++;
        size_t t = i - s; unsigned L = lane_of(&p, key); Prev *q = &pv[L]; uint64_t a, b; int done = 0;
        if (t) tokens++;
        if (pred && t && t == q->n) {
            if (!memcmp(x + s, x + q->at, t)) { putb(&l[L], "\1", 1); done = 1; }
            else if (number(x + s, t, &a) && number(x + q->at, t, &b)) { char d[24]; int k = snprintf(d, sizeof d, "%c%llu", a > b ? 2 : 3, (unsigned long long)(a > b ? a - b : b - a)); if ((size_t)k < t) { putb(&l[L], d, (size_t)k); done = 1; } }
        }
        hits += (size_t)done; if (!done) putb(&l[L], x + s, t);
        putb(&l[L], "\n", 1); if (t) { q->at = s; q->n = (uint32_t)t; }
        if (i == n) break;
        putb(&l[LN], x + i, 1); advance(&p, x + s, t, x[i]); i++;
    }
    uint8_t h[10]; putb(o, h, leb_put(h, l[LN].n)); for (int i = 0; i < LN; i++) putb(o, h, leb_put(h, l[i].n));
    putb(o, l[LN].p, l[LN].n); for (int i = 0; i < LN; i++) putb(o, l[i].p, l[i].n);
}
/* -1 on any malformed input. Output is limited to `max` bytes. */
static int dec_lanes(const uint8_t *z, size_t n, int mode, Buf *o, size_t max) {
    int key = mode >= 3, pred = !(mode & 1); size_t at = 0, pos[LN + 1], end[LN + 1]; uint64_t len[LN + 1]; Prev pv[LN] = {{0, 0}}; Pos p = {0, 0};
    if (leb_get(z, n, &at, &len[LN])) return -1;
    for (int i = 0; i < LN; i++) if (leb_get(z, n, &at, &len[i])) return -1;
    for (int j = 0; j <= LN; j++) { int i = j ? j - 1 : LN; if (len[i] > n - at) return -1; pos[i] = at; at += (size_t)len[i]; end[i] = at; }
    if (at != n) return -1;
    for (;;) {
        unsigned L = lane_of(&p, key); Prev *q = &pv[L]; size_t s = pos[L], e = s, out = o->n;
        while (e < end[L] && z[e] != '\n') e++;
        if (e == end[L]) return -1;
        pos[L] = e + 1; size_t t = e - s;
        if (pred && t && z[s] <= 3) {
            uint64_t a, b;
            if (!q->n || o->n + q->n > max) return -1;
            if (z[s] == 1) { if (t != 1) return -1; putb(o, NULL, 0); Buf c = {0}; putb(&c, o->p + q->at, q->n); putb(o, c.p, c.n); free(c.p); }
            else { if (z[s] < 1 || !number(z + s + 1, t - 1, &a) || !number(o->p + q->at, q->n, &b)) return -1;
                if (z[s] == 3 && a > b) return -1;
                char d[32]; int k = snprintf(d, sizeof d, "%0*llu", (int)q->n, (unsigned long long)(z[s] == 2 ? b + a : b - a)); if (k != (int)q->n) return -1; putb(o, d, (size_t)k); }
        } else { if (o->n + t > max) return -1; for (size_t i = s; i < e; i++) if (!tok(z[i])) return -1; putb(o, z + s, t); }
        t = o->n - out; if (t) { q->at = out; q->n = (uint32_t)t; }
        if (pos[LN] == end[LN]) break;
        uint8_t d = z[pos[LN]++]; if (tok(d) || o->n >= max) return -1;
        putb(o, &d, 1); advance(&p, o->p + out, t, d);
    }
    for (int i = 0; i < LN; i++) if (pos[i] != end[i]) return -1;
    return 0;
}
/* S0's digit columns: zero markers in the skeleton, 64 lanes of digit values, optional delta mod 10. */
static void digits(const uint8_t *x, size_t n, int pred, Buf *o, int inv, size_t marks) {
    size_t cnt[65] = {0}, c = 0; uint8_t pv[64] = {0}; const uint8_t *t = x + n;
    for (size_t i = 0; i < n; i++) { if (x[i] == '\n') c = 0; if (x[i] >= '0' && x[i] <= '9') { cnt[c + 1]++; if (c < 63) c++; } }
    for (int i = 0; i < 64; i++) cnt[i + 1] += cnt[i];
    size_t base = o->n, m = cnt[64]; putb(o, x, n); if (!inv) { uint8_t *z = calloc(1, m + 1); if (!z) die("memory"); putb(o, z, m); free(z); } else if (m != marks) die("marker count");
    c = 0; for (size_t i = 0; i < n; i++) { if (x[i] == '\n') c = 0;
        if (x[i] >= '0' && x[i] <= '9') { size_t k = cnt[c]++; if (inv) { unsigned v = t[k] - 48u; if (v > 9) die("digit"); if (pred) v = (v + pv[c]) % 10; o->p[base + i] = (uint8_t)(48 + v); pv[c] = (uint8_t)v; }
            else { unsigned v = x[i] - 48u; o->p[base + n + k] = (uint8_t)(48 + (pred ? (v + 10 - pv[c]) % 10 : v)); o->p[base + i] = '0'; pv[c] = (uint8_t)v; }
            if (c < 63) c++; } }
}
static void encode(const uint8_t *x, size_t n, int mode, Buf *o) {
    uint8_t m = (uint8_t)mode, h[10]; putb(o, &m, 1);
    if (!mode) putb(o, x, n); else if (mode <= 4) enc_lanes(x, n, mode, o); else { putb(o, h, leb_put(h, n)); digits(x, n, mode == 6, o, 0, 0); }
}
static int decode(const uint8_t *z, size_t n, Buf *o, size_t max) {
    if (!n || z[0] > 6) return -1;
    if (!z[0]) { if (n - 1 > max) return -1; putb(o, z + 1, n - 1); return 0; }
    if (z[0] <= 4) return dec_lanes(z + 1, n - 1, z[0], o, max);
    size_t at = 1; uint64_t l; if (leb_get(z, n, &at, &l) || l > n - at || l > max) return -1;
    digits(z + at, (size_t)l, z[0] == 6, o, 1, n - at - (size_t)l); return 0;
}
static uint64_t selftest(void) {
    static const uint8_t al[] = {'0', '1', '9', 'a', ' ', '\n', 0, 255}; uint64_t c = 0; Buf a = {0}, b = {0};
    for (size_t n = 0; n <= 6; n++) for (uint32_t v = 0; v < 1u << (3 * n); v++) { uint8_t x[6]; for (size_t i = 0; i < n; i++) x[i] = al[v >> 3 * i & 7];
        for (int m = 0; m <= 6; m++) { a.n = b.n = 0; encode(x, n, m, &a); if (decode(a.p, a.n, &b, n) || b.n != n || (n && memcmp(b.p, x, n))) die("selftest mismatch"); c++; } }
    uint32_t s = 7; for (int r = 0; r < 20000; r++) { uint8_t x[200]; size_t n = r % 200; for (size_t i = 0; i < n; i++) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; x[i] = (uint8_t)"0123456789 09a,\n"[s & 15]; }
        for (int m = 1; m <= 4; m++) { a.n = b.n = 0; encode(x, n, m, &a); if (decode(a.p, a.n, &b, n) || b.n != n || (n && memcmp(b.p, x, n))) die("selftest mismatch"); c++;
            for (size_t t = 0; t < a.n; t += 17) { uint8_t *g = malloc(t + 1); if (!g) die("memory"); if (t) memcpy(g, a.p, t); b.n = 0; if (!decode(g, t, &b, n)) die("truncation accepted"); free(g); c++; }
            uint8_t *g = malloc(a.n); if (!g) die("memory"); memcpy(g, a.p, a.n); g[1 + s % (a.n - 1)] ^= (uint8_t)(1 + s % 255); b.n = 0; (void)decode(g, a.n, &b, 1000); free(g); } }
    free(a.p); free(b.p); return c;
}
int main(int ac, char **av) {
    if (ac == 2 && !strcmp(av[1], "selftest")) { printf("lanes: %llu checks passed\n", (unsigned long long)selftest()); return 0; }
    Buf x = {0}, o = {0}; uint8_t t[65536]; size_t k; while ((k = fread(t, 1, sizeof t, stdin))) putb(&x, t, k);
    if (ferror(stdin) || !x.p) putb(&x, t, 0);
    if (ac == 3 && !strcmp(av[1], "enc") && av[2][0] >= '0' && av[2][0] <= '6') encode(x.p, x.n, av[2][0] - '0', &o);
    else if (ac == 2 && !strcmp(av[1], "dec")) { if (decode(x.p, x.n, &o, (size_t)1 << 30)) die("malformed input"); }
    else if (ac == 2 && !strcmp(av[1], "stat")) { size_t d = 0; for (size_t i = 0; i < x.n; i++) d += x.p[i] >= '0' && x.p[i] <= '9'; encode(x.p, x.n, 2, &o); printf("%.4f,%.4f\n", (double)hits / (double)(tokens + !tokens), (double)d / (double)(x.n + !x.n)); return 0; }
    else { fputs("usage: see lanes.c\n", stderr); return 2; }
    if (fwrite(o.p, 1, o.n, stdout) != o.n || fflush(stdout)) die("write"); return 0;
}
