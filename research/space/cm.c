/* S-CM: which spacecraft ideas help a bitwise context mixer? Test-only C17 experiment.
   A small order-N mixing coder in which each idea is one switchable context. Sizes are real
   arithmetic-coded bytes; `-d` also decodes and compares. Integer arithmetic only.
   usage: cm [-d] [-n maxbytes] [-w rowbytes] [-s samplebytes] mask[,mask...] file...
   Output: file,bytes,mask,coded_bytes,enc_MiB_per_cpu_s,dec_MiB_per_cpu_s */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
enum { /* spacecraft-derived contexts */
    X_ABOVE = 1,    /* previous row, same column: above, above-next, left */
    X_COL = 2,      /* column number and above */
    X_FIELD = 4,    /* field-aligned previous row: aligned byte, its successor, left */
    X_LANE = 8,     /* per-lane statistics: field ordinal, offset in field, left */
    X_DELTA = 16,   /* numeric delta: aligned byte, equal-so-far flag, carry-possible flag, lane */
    X_KEY = 32,     /* last JSON-like key, offset since it, left */
    X_MED = 64,     /* byte-wise MED of left/above/upper-left at a fixed sample stride and row */
    X_RESID = 128,  /* above-left residual: (left - upper-left) and above */
    /* generic controls that cost the same as one extra context */
    X_O5 = 256, X_SPARSE = 512, X_BIGRAM = 1024,
    X_SELECT = 2048 /* choose a mixer weight set by field-aligned agreement; adds no context */
};
#define NBASE 6
#define NMAX (NBASE + 11)
#define NIN (2 * NMAX + 3)
#define TBITS 18 /* 64-byte buckets per context: 16 MiB */
#ifndef LRATE
#define LRATE 8 /* mixer step, chosen on 256 KiB of three training files; flat optimum */
#endif
static int32_t stretch_t[4096], recip[1024];
static int squash(int d) {
    static const int t[33] = {1,2,3,6,10,16,27,45,73,120,194,310,488,747,1101,1546,2047,2549,2994,3348,
        3607,3785,3901,3975,4022,4050,4068,4079,4085,4089,4092,4093,4094};
    if (d > 2047) return 4095;
    if (d < -2047) return 0;
    int w = d & 127; d = (d >> 7) + 16;
    return (t[d] * (128 - w) + t[d + 1] * w + 64) >> 7;
}
static void tables(void) {
    int pi = 0;
    for (int x = -2047; x <= 2047; x++) { int v = squash(x); for (int j = pi; j <= v; j++) stretch_t[j] = x; pi = v + 1; }
    for (int j = pi; j < 4096; j++) stretch_t[j] = 2047;
    for (int i = 0; i < 1024; i++) recip[i] = 65536 * 2 / (2 * i + 3);
}
typedef struct { uint16_t t[33]; } Apm;
typedef struct {
    unsigned mask, nctx; size_t w, s;
    uint32_t *tab[NMAX], *b[NMAX], h[NMAX];
    uint32_t c0, c4, word, pword;
    const uint8_t *buf; size_t pos;
    size_t ls, pls, pll;                 /* line start, previous line start and length */
    uint32_t fs[256], pfs[256]; unsigned nf, pnf; /* field starts, relative to the line */
    int eq; uint32_t key, str; int inq; size_t kpos;
    uint32_t *mh; size_t mp; int ml;     /* match model */
    uint32_t mm[64 * 2];
    int in[NIN], nin, pr, prm[2], sel[2]; int32_t *wt[2];
    Apm *a1, *a2; uint32_t i1, i2;
} Model;
static uint32_t hsh(uint32_t a, uint32_t b) { uint32_t h = a * 0x2F0B4C47u + b * 0x9E3779B1u + 0x5BD1E995u; return h ^ h >> 15; }
static void *zalloc(size_t n) { void *p = calloc(1, n); if (!p) { fputs("out of memory\n", stderr); exit(1); } return p; }
static int alnum(uint8_t c) { return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z') || c >= 128; }
static void nibble(Model *m) { /* select one 64-byte bucket per context; slot 0 is the check */
    for (unsigned i = 0; i < m->nctx; i++) {
        uint32_t k = hsh(m->h[i], m->c0 + i * 257), *b = m->tab[i] + ((size_t)(k >> (32 - TBITS)) << 4);
        uint32_t chk = k * 0xD6E8FEB9u | 1u;
        if (b[0] != chk) { b[0] = chk; for (int j = 1; j < 16; j++) b[j] = 0x80000000u; }
        m->b[i] = b;
    }
}
static void contexts(Model *m) {
    const uint8_t *x = m->buf; size_t p = m->pos, col = p - m->ls; uint32_t c4 = m->c4, c1 = c4 & 255; unsigned n = 0;
    const uint8_t *pl = x + m->pls;
    uint32_t ab = col < m->pll ? pl[col] : 0, ab2 = col + 1 < m->pll ? pl[col + 1] : 0;
    unsigned f = m->nf ? m->nf - 1 : 0, off = (unsigned)(col - m->fs[f]);
    uint32_t al = 0, al2 = 0;
    if (f < m->pnf) {
        size_t q = m->pfs[f] + (size_t)off, end = f + 1 < m->pnf ? m->pfs[f + 1] : m->pll;
        if (q < end) { al = pl[q]; al2 = q + 1 < m->pll ? pl[q + 1] : 0; } else al = 256; /* field is longer than above */
    }
    m->h[n++] = 0; m->h[n++] = c1; m->h[n++] = c4 & 0xffff; m->h[n++] = c4 & 0xffffff; m->h[n++] = c4;
    m->h[n++] = hsh(m->word, c1);
    if (m->mask & X_ABOVE) m->h[n++] = ab << 16 | ab2 << 8 | c1;
    if (m->mask & X_COL) m->h[n++] = (uint32_t)(col < 65535 ? col : 65535) << 8 | ab;
    if (m->mask & X_FIELD) m->h[n++] = al << 16 | al2 << 8 | c1;
    if (m->mask & X_LANE) m->h[n++] = f << 16 | (off < 255 ? off : 255) << 8 | c1;
    if (m->mask & X_DELTA) m->h[n++] = (f << 12 | al << 2 | (uint32_t)m->eq << 1 | (al2 == '9')) * 2 + (off == 0);
    if (m->mask & X_KEY) { size_t o = p - m->kpos; m->h[n++] = hsh(m->key, (uint32_t)(o < 255 ? o : 255) << 8 | c1); }
    if (m->mask & (X_MED | X_RESID)) {
        size_t s = m->s, w = m->w; int a = p >= s ? x[p - s] : 0, b = p >= w ? x[p - w] : 0, c = p >= w + s ? x[p - w - s] : 0;
        int lo = a < b ? a : b, hi = a < b ? b : a, med = c >= hi ? lo : c <= lo ? hi : a + b - c;
        uint32_t ph = (uint32_t)(p % s);
        if (m->mask & X_MED) m->h[n++] = ph << 16 | (uint32_t)med << 8 | (ph ? c1 : (uint32_t)(hi - lo) >> 3);
        if (m->mask & X_RESID) m->h[n++] = ph << 16 | (uint32_t)((a - c) & 255) << 8 | (uint32_t)b;
    }
    if (m->mask & X_O5) m->h[n++] = hsh(c4, p >= 5 ? x[p - 5] : 0);
    if (m->mask & X_SPARSE) m->h[n++] = c4 & 0xffff00;
    if (m->mask & X_BIGRAM) m->h[n++] = hsh(hsh(m->word, m->pword), c1);
    for (unsigned i = 0; i < n; i++) m->h[i] = hsh(m->h[i], i + 1);
    m->nctx = n;
    m->sel[1] = (m->mask & X_SELECT) ? 1 + (al == 256 ? 2 : al == ab) + 3 * m->eq + 6 * (off == 0) : 0;
}
static void byte_done(Model *m, uint8_t c) { /* m->buf[pos] == c already */
    size_t p = m->pos++; m->c4 = m->c4 << 8 | c;
    if (alnum(c)) m->word = hsh(m->word, c); else if (m->word) { m->pword = m->word; m->word = 0; }
    unsigned f = m->nf ? m->nf - 1 : 0; size_t col = p - m->ls, off = col - m->fs[f];
    uint32_t al = f < m->pnf && m->pfs[f] + off < m->pll ? m->buf[m->pls + m->pfs[f] + off] : 256u;
    if (al != c) m->eq = 0;
    if (c == '"') { if (m->inq) m->inq = 0; else { m->inq = 1; m->str = 0; } }
    else if (c == ':' && !m->inq && m->str) { m->key = m->str; m->kpos = p + 1; }
    else if (m->inq) m->str = hsh(m->str, c);
    if (c == '\n') {
        m->pls = m->ls; m->pll = col + 1; memcpy(m->pfs, m->fs, sizeof m->fs); m->pnf = m->nf;
        m->ls = p + 1; m->nf = 1; m->fs[0] = 0; m->eq = 1; m->inq = 0;
    } else if (!alnum(c) && m->nf < 256) { m->fs[m->nf++] = (uint32_t)(col + 1); m->eq = 1; }
    /* match model: verify, extend or look up by hash of the last 6 bytes */
    if (m->ml && m->buf[m->mp] == c) { m->mp++; if (m->ml < 65535) m->ml++; } else m->ml = 0;
    if (m->pos >= 6) {
        uint32_t h = 0; for (int i = 1; i <= 6; i++) h = hsh(h, m->buf[m->pos - (size_t)i]);
        h >>= 12;
        if (!m->ml && m->mh[h]) { m->mp = m->mh[h]; while (m->ml < 32 && (size_t)m->ml < m->mp && m->buf[m->mp - 1 - (size_t)m->ml] == m->buf[m->pos - 1 - (size_t)m->ml]) m->ml++; }
        m->mh[h] = (uint32_t)m->pos;
    }
}
static int mbucket(int l) { return l < 16 ? l : l < 32 ? 16 : l < 64 ? 17 : l < 256 ? 18 : 19; }
static void predict(Model *m) {
    int n = 0, bit = -1, mb = 0;
    unsigned lo = m->c0 >= 16 ? m->c0 & 15 : m->c0, bits = 0; for (uint32_t t = m->c0; t > 1; t >>= 1) bits++;
    if (bits >= 4) lo = (m->c0 & ((1u << (bits - 4)) - 1)) | 1u << (bits - 4);
    for (unsigned i = 0; i < m->nctx; i++) {
        uint32_t v = m->b[i][lo]; int q = (int)(v >> 20), cnt = (int)(v & 1023);
        m->in[n++] = cnt ? stretch_t[q] : 0;
        m->in[n++] = cnt ? (q - 2048) * (cnt < 4 ? cnt : 4) >> 3 : 0;
    }
    if (m->ml) { uint32_t e = m->buf[m->mp] | 256u; if (e >> (8 - bits) == m->c0) { bit = e >> (7 - bits) & 1; mb = mbucket(m->ml); } }
    if (bit >= 0) { int st = stretch_t[m->mm[mb * 2 + bit] >> 20]; m->in[n++] = st; m->in[n++] = bit ? m->ml < 32 ? m->ml * 16 : 512 : m->ml < 32 ? -m->ml * 16 : -512; }
    else { m->in[n++] = 0; m->in[n++] = 0; }
    m->in[n++] = 256; m->nin = n;
    m->sel[0] = (int)m->c0 + (bit >= 0 ? 256 : 0);
    int sum = 0;
    for (int k = 0; k < 2; k++) {
        int32_t *w = m->wt[k] + (size_t)(k ? m->sel[1] * 20 + mb : m->sel[0]) * NIN; int64_t d = 0;
        for (int i = 0; i < n; i++) d += (int64_t)w[i] * m->in[i];
        int st = (int)(d >> 16); st = st > 2047 ? 2047 : st < -2047 ? -2047 : st;
        m->prm[k] = squash(st); sum += st;
    }
    int st = sum / 2, pr = squash(st), x = st + 2048, ix = x >> 7, fr = x & 127;
    m->i1 = m->c0; m->i2 = (hsh(m->c4 & 0xffff, m->c0) >> 16);
    int p1 = (m->a1[m->i1].t[ix] * (128 - fr) + m->a1[m->i1].t[ix + 1] * fr) >> 11;
    int p2 = (m->a2[m->i2].t[ix] * (128 - fr) + m->a2[m->i2].t[ix + 1] * fr) >> 11;
    m->sel[0] |= (ix + (fr > 63)) << 16;
    m->pr = (2 * pr + p1 + p2 + 2) >> 2; m->pr = m->pr < 1 ? 1 : m->pr > 4094 ? 4094 : m->pr;
    m->mm[126] = (uint32_t)(bit + 1); m->mm[127] = (uint32_t)mb;
}
static void update(Model *m, int y) {
    int ix = m->sel[0] >> 16, s0 = m->sel[0] & 0xffff, mb = (int)m->mm[127], bit = (int)m->mm[126] - 1;
    for (int k = 0; k < 2; k++) {
        int32_t *w = m->wt[k] + (size_t)(k ? m->sel[1] * 20 + mb : s0) * NIN; int e = ((y << 12) - m->prm[k]) * LRATE;
        for (int i = 0; i < m->nin; i++) w[i] += (m->in[i] * e + 8192) >> 14;
    }
    uint16_t *t = &m->a1[m->i1].t[ix]; *t = (uint16_t)(*t + ((y * 65535 - *t) >> 7)); t = &m->a2[m->i2].t[ix]; *t = (uint16_t)(*t + ((y * 65535 - *t) >> 6));
    if (bit >= 0) { uint32_t *v = &m->mm[mb * 2 + bit]; *v = (uint32_t)((int64_t)*v + (((int64_t)(y ? 0xffffffffu : 0) - *v) >> 7)); }
    unsigned bits = 0; for (uint32_t c = m->c0; c > 1; c >>= 1) bits++;
    unsigned lo = bits >= 4 ? (m->c0 & ((1u << (bits - 4)) - 1)) | 1u << (bits - 4) : m->c0;
    for (unsigned i = 0; i < m->nctx; i++) {
        uint32_t *v = &m->b[i][lo]; uint32_t c = *v & 1023; int64_t p = *v >> 10;
        p += (((int64_t)(y ? (1 << 22) - 1 : 0) - p) * recip[c]) >> 16; *v = (uint32_t)p << 10 | (c < 127 ? c + 1 : c);
    }
    m->c0 = m->c0 << 1 | (uint32_t)y;
    if (m->c0 >= 16 && m->c0 < 32) nibble(m);
}
static Model *mnew(unsigned mask, size_t w, size_t s, const uint8_t *buf) {
    Model *m = zalloc(sizeof *m); m->mask = mask; m->w = w; m->s = s; m->buf = buf; m->c0 = 1; m->nf = 1; m->eq = 1;
    unsigned n = NBASE; for (unsigned b = 0; b < 11; b++) n += mask >> b & 1;
    for (unsigned i = 0; i < n; i++) m->tab[i] = zalloc((size_t)64 << TBITS);
    m->mh = zalloc(sizeof(uint32_t) << 20); m->a1 = zalloc(sizeof(Apm) * 256); m->a2 = zalloc(sizeof(Apm) * 65536);
    for (int i = 0; i < 65536; i++) for (int j = 0; j < 33; j++) { m->a2[i].t[j] = (uint16_t)(squash((j - 16) * 128) * 16); if (i < 256) m->a1[i].t[j] = m->a2[i].t[j]; }
    for (int i = 0; i < 40; i++) m->mm[i] = i & 1 ? 0xC0000000u : 0x40000000u;
    for (int k = 0; k < 2; k++) { size_t q = (size_t)(k ? 13 * 20 : 512) * NIN; m->wt[k] = zalloc(q * 4); for (size_t i = 0; i < q; i++) m->wt[k][i] = 1 << 14; }
    contexts(m); nibble(m); predict(m);
    return m;
}
static void mfree(Model *m) { for (int i = 0; i < NMAX; i++) free(m->tab[i]); free(m->mh); free(m->a1); free(m->a2); free(m->wt[0]); free(m->wt[1]); free(m); }
/* Codes n bytes. Encoding reads x and writes z; decoding reads z and writes x. */
static size_t code(int dec, uint8_t *x, size_t n, uint8_t *z, size_t cap, unsigned mask, size_t w, size_t s) {
    Model *m = mnew(mask, w, s, x); uint32_t lo = 0, hi = 0xffffffffu, v = 0; size_t k = 0;
    if (dec) for (int i = 0; i < 4; i++) v = v << 8 | (k < cap ? z[k++] : 0);
    for (size_t i = 0; i < n; i++) {
        uint32_t c = dec ? 0 : x[i];
        for (int b = 7; b >= 0; b--) {
            uint32_t mid = lo + (uint32_t)(((uint64_t)(hi - lo) * (uint32_t)m->pr) >> 12); int y;
            if (dec) { y = v <= mid; c = c << 1 | (uint32_t)y; } else y = c >> b & 1;
            if (y) hi = mid; else lo = mid + 1;
            while (!((lo ^ hi) >> 24)) {
                if (dec) v = v << 8 | (k < cap ? z[k++] : 0); else { if (k == cap) { fputs("overflow\n", stderr); exit(1); } z[k++] = (uint8_t)(hi >> 24); }
                lo <<= 8; hi = hi << 8 | 255;
            }
            update(m, y);
            if (b == 0) { x[i] = (uint8_t)c; byte_done(m, (uint8_t)c); m->c0 = 1; contexts(m); nibble(m); }
            predict(m);
        }
    }
    if (!dec) for (int i = 0; i < 4; i++) { z[k++] = (uint8_t)(lo >> 24); lo <<= 8; }
    mfree(m); return k;
}
static double now(void) { return (double)clock() / CLOCKS_PER_SEC; } /* CPU time: the host is shared */
int main(int ac, char **av) {
    size_t lim = (size_t)1 << 30, w = 1024, s = 1; int dec = 0, i = 1;
    for (; i < ac && av[i][0] == '-'; i++) {
        if (av[i][1] == 'd') dec = 1; else if (i + 1 < ac) { size_t v = strtoull(av[i + 1], 0, 10); if (av[i][1] == 'n') lim = v; else if (av[i][1] == 'w') w = v; else s = v; i++; }
    }
    if (ac - i < 2 || !s || !w) { fputs("usage: cm [-d] [-n max] [-w row] [-s sample] masks file...\n", stderr); return 2; }
    char *masks = av[i++]; tables();
    for (; i < ac; i++) {
        FILE *f = fopen(av[i], "rb"); if (!f) { perror(av[i]); return 1; }
        fseek(f, 0, SEEK_END); long L = ftell(f); rewind(f); size_t n = (size_t)L < lim ? (size_t)L : lim;
        uint8_t *x = zalloc(n + 1), *z = zalloc(n + n / 8 + 64), *y = zalloc(n + 1);
        if (fread(x, 1, n, f) != n) return 1;
        fclose(f);
        for (char *p = masks; *p;) {
            unsigned mask = (unsigned)strtoul(p, &p, 10); if (*p == ',') p++;
            double t0 = now(); size_t k = code(0, x, n, z, n + n / 8 + 60, mask, w, s); double t1 = now(), t2 = t1;
            if (dec) { code(1, y, n, z, k, mask, w, s); t2 = now(); if (memcmp(x, y, n)) { fprintf(stderr, "MISMATCH %s %u\n", av[i], mask); return 1; } }
            char *b = strrchr(av[i], '/'); double M = (double)n / 1048576;
            printf("%s,%zu,%u,%zu,%.2f,%.2f\n", b ? b + 1 : av[i], n, mask, k + 8, M / (t1 - t0 + 1e-9), dec ? M / (t2 - t1 + 1e-9) : 0.0); fflush(stdout);
        }
        free(x); free(y); free(z);
    }
    return 0;
}
