/* Entropy backends for the four LZ streams: canonical Huffman (shipped, FORMAT.md section 3) against static
   rANS, order 0 and order 1. Every size is reconciled: model + ideal bits + coder loss = emitted bytes.
   Also reconciles the CM coder. backends -t runs corner cases and corruption checks. Usage: backends file... */
#include <math.h>
static double cm_bits;
#define CM_ACCOUNT(y, p) (cm_bits -= log2(((y) ? (double)(p) : 65536.0 - (p)) / 65536.0))
#include "entropy/cm.c"
#include "lz/lz.h"
#include <stdio.h>
#include <stdlib.h>

enum { PB = 12, M = 1 << PB, LOW = 1 << 23 };   /* state in [2^23, 2^31), one byte at a time */
typedef struct { size_t model, payload; double bits; } cost;

/* Frequencies summing to M, each present symbol at least 1; largest remainder goes to the largest count. */
static void normalise(const uint32_t *c, uint32_t *f)
{
    uint64_t n = 0;
    int sum = 0, big = 0;
    for (int s = 0; s < 256; s++) { n += c[s]; if (c[s] > c[big]) big = s; }
    for (int s = 0; s < 256; s++) {
        f[s] = c[s] ? (uint32_t)((c[s] * (uint64_t)M + n / 2) / n) : 0;
        if (c[s] && !f[s]) f[s] = 1;
        sum += (int)f[s];
    }
    while (sum > M) {                    /* take from the symbol that loses the fewest bits */
        int best = -1; double bl = 1e300;
        for (int s = 0; s < 256; s++) if (f[s] > 1) {
            const double l = c[s] * log2((double)f[s] / (f[s] - 1));
            if (l < bl) { bl = l; best = s; }
        }
        f[best]--; sum--;
    }
    f[big] += (uint32_t)(M - sum);
}
/* Table: 1 byte count-1 of present symbols, then per symbol its value and a 1- or 2-byte frequency-1. */
static uint8_t *put_table(uint8_t *p, const uint32_t *f)
{
    uint8_t *n = p++;
    int k = 0;
    for (int s = 0; s < 256; s++) if (f[s]) {
        const uint32_t v = f[s] - 1;
        *p++ = (uint8_t)s; k++;
        if (v < 128) *p++ = (uint8_t)v; else { *p++ = (uint8_t)(128 | v >> 8); *p++ = (uint8_t)v; }
    }
    *n = (uint8_t)(k - 1);
    return p;
}
static const uint8_t *get_table(const uint8_t *p, const uint8_t *e, uint32_t *f)
{
    memset(f, 0, 256 * sizeof *f);
    if (p == e) return NULL;
    int last = -1;
    uint32_t sum = 0;
    for (int k = *p++ + 1; k--; ) {
        if (e - p < 2) return NULL;
        const int s = *p++;
        uint32_t v = *p++;
        if (v & 128) { if (p == e) return NULL; v = (v & 127) << 8 | *p++; if (v < 128) return NULL; }
        if (s <= last || v >= M) return NULL;
        f[s] = v + 1; sum += v + 1; last = s;
    }
    return sum == M ? p : NULL;
}
/* Stream: order (0/1), tables, 4-byte state, bytes. Order 1 lists its contexts first. Returns the size. */
static size_t rans_enc(const uint8_t *x, uint32_t n, int order, uint8_t *dst, cost *k)
{
    static uint32_t c[256][256], f[256][256], cum[256][257];
    uint8_t *p = dst;
    memset(c, 0, sizeof c); memset(f, 0, sizeof f);
    memset(k, 0, sizeof *k);
    *p++ = (uint8_t)order;
    if (!n) return 1;
    for (uint32_t i = 0; i < n; i++) c[order && i ? x[i - 1] : 0][x[i]]++;
    for (int q = 0; q < (order ? 256 : 1); q++) {
        uint32_t t = 0;
        for (int s = 0; s < 256; s++) t += c[q][s];
        if (order) *p++ = t > 0;
        if (!t) continue;
        normalise(c[q], f[q]);
        p = put_table(p, f[q]);
        for (int s = 0; s < 256; s++) { cum[q][s + 1] = cum[q][s] + f[q][s]; if (c[q][s]) k->bits -= c[q][s] * log2((double)f[q][s] / M); }
    }
    k->model = (size_t)(p - dst);
    uint8_t *buf = malloc(2 * (size_t)n + 16), *b = buf + 2 * (size_t)n + 16, *e = b;
    uint32_t st = LOW;
    for (uint32_t i = n; i--; ) {        /* last symbol first, so that the decoder runs forward */
        const uint32_t *ff = f[order && i ? x[i - 1] : 0], fr = ff[x[i]], cu = cum[order && i ? x[i - 1] : 0][x[i]];
        while (st >= ((uint32_t)(LOW >> PB) << 8) * fr) { *--b = (uint8_t)st; st >>= 8; }
        st = (st / fr << PB) + st % fr + cu;
    }
    for (int i = 0; i < 4; i++) *p++ = (uint8_t)(st >> 8 * i);
    memcpy(p, b, (size_t)(e - b));
    p += e - b;
    k->payload = (size_t)(p - dst) - k->model;
    free(buf);
    return (size_t)(p - dst);
}
/* 0 = ok. Reads only src[0..len), writes only x[0..n), and does O(n + tables) work whatever the input. */
static int rans_dec(const uint8_t *src, size_t len, uint8_t *x, uint32_t n)
{
    static uint32_t f[256][256];
    static uint16_t cum[256][256];
    static uint8_t sym[256][M];
    const uint8_t *p = src, *e = src + len;
    if (!len || *p > 1) return 1;
    const int order = *p++;
    uint8_t have[256] = {0};
    if (!n) return p != e;
    for (int q = 0; q < (order ? 256 : 1); q++) {
        if (order) { if (p == e || *p > 1) return 1; if (!*p++) continue; }
        if (!(p = get_table(p, e, f[q]))) return 1;
        have[q] = 1;
        uint32_t t = 0;
        for (int s = 0; s < 256; s++) { cum[q][s] = (uint16_t)t; memset(sym[q] + t, s, f[q][s]); t += f[q][s]; }
    }
    if (e - p < 4) return 1;
    uint32_t st = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    p += 4;
    if (st < LOW || st >> 31) return 1;
    for (uint32_t i = 0; i < n; i++) {
        const int q = order && i ? x[i - 1] : 0;
        if (!have[q]) return 1;
        const uint32_t r = st & (M - 1);
        const int s = sym[q][r];
        x[i] = (uint8_t)s;
        st = f[q][s] * (st >> PB) + r - cum[q][s];
        while (st < LOW) { if (p == e) return 1; st = st << 8 | *p++; }
    }
    return st != LOW || p != e;          /* the encoder started from exactly LOW */
}
/* Size of the shipped mode-2 stream, and its ideal bits under the 2^-length model. */
static size_t huff(const uint8_t *x, uint32_t n, cost *k)
{
    uint32_t c[256] = {0};
    uint8_t l[256] = {0};
    memset(k, 0, sizeof *k);
    if (!n) return 0;
    int distinct = 0, top = 0;
    for (uint32_t i = 0; i < n; i++) c[x[i]]++;
    for (int s = 0; s < 256; s++) if (c[s]) { distinct++; top = s; }
    if (distinct == 1) { k->model = 2; return 2; }
    lz_code_lengths(c, 256, l);
    for (int s = 0; s < 256; s++) k->bits += (double)c[s] * l[s];
    int nib = 0;                         /* same run rules as emit.c: 13 r, 14 r, 15 r s */
    for (int s = 0; s <= top; ) {
        int run = 1;
        while (s + run <= top && l[s + run] == l[s]) run++;
        if (!l[s] && run >= 3) { run = run > 274 ? 274 : run; nib += run >= 19 ? 3 : 2; s += run; continue; }
        nib++; s++; run--;
        while (run >= 3) { const int t = run > 18 ? 18 : run; nib += 2; run -= t; s += t; }
    }
    k->payload = (size_t)((k->bits + 7) / 8);
    k->model = 2 + (size_t)(nib + 1) / 2 + (k->payload < 128 ? 1 : k->payload < 16384 ? 2 : 3);
    return k->model + k->payload;
}
static double h0(const uint8_t *x, uint32_t n)
{
    double c[256] = {0}, b = 0;
    for (uint32_t i = 0; i < n; i++) c[x[i]]++;
    for (int s = 0; s < 256; s++) if (c[s] > 0) b -= c[s] * log2(c[s] / n);
    return b / 8;
}
#define REQ(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static int selftest(void)
{
    static uint8_t x[70000], y[70000], z[200000];
    uint32_t rng = 1;
    cost k;
    int accepted = 0, tried = 0;
    for (int kind = 0; kind < 6; kind++) for (int order = 0; order < 2; order++) {
        static const uint32_t len[] = {0, 1, 2, 3, 257, 70000};
        for (int q = 0; q < 6; q++) {
            const uint32_t n = len[q];
            for (uint32_t i = 0; i < n; i++) {
                rng = rng * 1664525u + 1013904223u;
                const uint32_t r = rng >> 16;
                x[i] = (uint8_t)(kind == 0 ? 7 : kind == 1 ? (r % 9000 == 0) : kind == 2 ? r & 1 : kind == 3 ? r : kind == 4 ? (r & r >> 8) : i);
            }
            const size_t m = rans_enc(x, n, order, z, &k);
            memset(y, 0xAA, sizeof y);
            REQ(!rans_dec(z, m, y, n) && !memcmp(x, y, n));
            if (n < sizeof y) REQ(y[n] == 0xAA);
            for (size_t cut = m > 40 ? m - 40 : 0; cut < m; cut++) {
                uint8_t *c = malloc(cut ? cut : 1);
                memcpy(c, z, cut);
                REQ(rans_dec(c, cut, y, n));
                free(c);
            }
            for (int d = 0; d < 20 && n; d++) {
                uint8_t *c = malloc(m);
                memcpy(c, z, m);
                rng = rng * 1664525u + 1013904223u;
                c[(rng >> 8) % m] ^= (uint8_t)(1 + (rng & 127));
                tried++;
                if (!rans_dec(c, m, y, n)) accepted++;
                free(c);
            }
        }
    }
    printf("backends: ok, %d of %d random byte changes went undetected by the coder itself\n", accepted, tried);
    return 0;
}
int main(int argc, char **argv)
{
    static const aer_allocator heap;
    if (argc > 1 && !strcmp(argv[1], "-t")) return selftest();
    printf("| file | stream | symbols | H0 bytes | Huffman = model + bits + loss | rANS o0 = model + bits + loss | rANS o1 = model + bits + loss |\n|---|---|--:|--:|--:|--:|--:|\n");
    size_t T[3] = {0};
    for (int a = 1; a < argc; a++) {
        FILE *fp = fopen(argv[a], "rb");
        if (!fp) return 1;
        fseek(fp, 0, SEEK_END); uint32_t n = (uint32_t)ftell(fp); rewind(fp);
        if (n > 1u << 23) n = 1u << 23;  /* one block */
        uint8_t *in = malloc(n), *lit = malloc(n + 1), *s[3], *tmp = malloc(2 * (size_t)n + 300000), *chk = malloc(n + 1);
        if (fread(in, 1, n, fp) != n) return 1;
        fclose(fp);
        aer_lz *z = aer_lz_new(&heap, 9, 23);
        const lz_seq *seq;
        const uint32_t ns = lz_parse(z, in, 0, 0, n, &seq);
        for (int i = 0; i < 3; i++) s[i] = malloc(ns + 1);
        uint32_t nl = 0, p = 0;
        double extra = 0;
        for (uint32_t i = 0; i < ns; i++) {
            const uint32_t v[3] = {seq[i].ll, seq[i].ml - 3, seq[i].ofv};
            for (int j = 0; j < 3; j++) { s[j][i] = (uint8_t)lz_bucket(v[j]); extra += lz_bucket_bits(s[j][i]); }
            memcpy(lit + nl, in + p, seq[i].ll); nl += seq[i].ll; p += seq[i].ll + seq[i].ml;
        }
        memcpy(lit + nl, in + p, n - p); nl += n - p;
        const char *nm = strrchr(argv[a], '/'), *sn[4] = {"LIT", "LL", "ML", "OF"};
        size_t t[3] = {0};
        for (int j = 0; j < 4; j++) {
            const uint8_t *x = j ? s[j - 1] : lit;
            const uint32_t m = j ? ns : nl;
            cost k[3];
            size_t b[3];
            b[0] = huff(x, m, &k[0]);
            for (int o = 0; o < 2; o++) {
                b[1 + o] = rans_enc(x, m, o, tmp, &k[1 + o]);
                if (rans_dec(tmp, b[1 + o], chk, m) || memcmp(chk, x, m)) { printf("rANS MISMATCH\n"); return 1; }
            }
            printf("| %s | %s | %u | %.0f |", nm ? nm + 1 : argv[a], sn[j], m, h0(x, m));
            for (int o = 0; o < 3; o++) {
                printf(" %zu = %zu + %.0f + %.1f |", b[o], k[o].model, k[o].bits / 8, (double)b[o] - (double)k[o].model - k[o].bits / 8);
                t[o] += b[o];
            }
            printf("\n");
        }
        uint8_t *out = malloc(n + n / 8 + 64);
        aer_lz_reset(z);
        const size_t real = aer_lz_encode(z, in, 0, 0, n, out, n);
        aer_cm *c = aer_cm_new(&heap, aer_cm_size_code(n) | 0x10);
        cm_bits = 0;
        const size_t cm = aer_cm_encode(c, in, 0, 0, n, out, n + n / 8 + 64);
        printf("| %s | all + %.0f extra bytes | | | %.0f (aer_lz_encode %zu) | %.0f | %.0f |\n", nm ? nm + 1 : argv[a], extra / 8,
               (double)t[0] + extra / 8, real, (double)t[1] + extra / 8, (double)t[2] + extra / 8);
        fprintf(stderr, "| %s | %zu | 2 | %.1f | %.1f |\n", nm ? nm + 1 : argv[a], cm, cm_bits / 8, (double)cm - 2 - cm_bits / 8);
        for (int o = 0; o < 3; o++) T[o] += t[o];
        aer_cm_free(c); aer_lz_free(z);
        free(in); free(lit); free(tmp); free(chk); free(out);
        for (int i = 0; i < 3; i++) free(s[i]);
    }
    printf("| total | without extra bits | | | %zu | %zu | %zu |\n", T[0], T[1], T[2]);
    return 0;
}
