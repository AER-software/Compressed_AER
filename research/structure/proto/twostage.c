/* Section 0.5 experiment: reversible two-stage coder.
 *   twostage c IN OUT [-a0] [-r0] [-l MIN] [-b BYTES]   -a0 no anchors, -l minimum anchor length, -r0 no aligned residuals, -b report bytes spent up to BYTES
 *   twostage d IN OUT
 * Stage 1 (anchor.h) removes long matches. Stage 2 parses every gap with a price-based DP into literals, COPY and
 * ALIGN ops. ALIGN codes, per byte, a hit/miss flag against the byte on a fixed earlier diagonal and, on a miss, the
 * byte itself. Everything is in the one range-coded stream: no side files, one model reset at the start.
 * shortcut: 32-bit positions and whole input in memory, upgrade when inputs pass 128 MiB. */
#include "anchor.h"
#include <time.h>

static float g_cost[4097];                                   /* -log2(i/4096), parser prices only */
static void cost_init(void) { for (int i = 0; i <= 4096; i++) g_cost[i] = (float)-log2(((i ? i : 0.5)) / 4096.0); }
typedef struct { uint16_t a, b; } P;                         /* fast and slow estimate, averaged */
enum { LMIN = 3, NOPS = 4096, DEPTH = 48, NICE = 256 };
enum { K_FLAG, K_LIT, K_CLEN, K_CREF, K_ALEN, K_AREF, K_ROP, K_RREF, K_RFLAG, K_RMISS, K_N };
static const char *const kname[K_N] = { "op flags", "literals", "copy lengths", "copy references", "anchor lengths",
    "anchor references", "align lengths", "align references", "align hit flags", "align escapes (missed bytes)" };
typedef struct {
    P op[4][2], rep[3], len[3][64], lx[3][32][8], slot[4][64], low[64][16], o1[256][256], o2[65536][256], hit[16][4];
} Model;
typedef struct { Rc rc; Model *m; double bits[K_N]; size_t cnt[K_N]; uint32_t r[3]; int last; uint8_t *buf; size_t pos, n; } S;

static uint32_t pr(const P *p) { uint32_t v = ((uint32_t)p->a + p->b) >> 1; return v < 64 ? 64 : v > 65472 ? 65472 : v; }
static int bitp(S *s, int bit, P *p) {
    bit = rc_bit(&s->rc, bit, pr(p));
    if (bit) { p->a += (65535 - p->a) >> 4; p->b += (65535 - p->b) >> 7; } else { p->a -= p->a >> 4; p->b -= p->b >> 7; }
    return bit;
}
static uint32_t tree(S *s, uint32_t v, P *p, int k) {
    uint32_t c = 1; while (k--) c = c * 2 + (uint32_t)bitp(s, v >> k & 1, &p[c]); return c;
}
static void acct(S *s, int k) { s->rc.acct = s->rc.dec ? 0 : &s->bits[k]; }
static uint32_t o2h(uint8_t c1, uint8_t c2) { return (uint32_t)c2 << 8 | c1; }
static uint8_t lit(S *s, uint8_t v) {
    uint8_t c1 = s->pos ? s->buf[s->pos - 1] : 0, c2 = s->pos > 1 ? s->buf[s->pos - 2] : 0; uint32_t c = 1;
    P *x = s->m->o1[c1], *y = s->m->o2[o2h(c1, c2)];
    for (int k = 7; k >= 0; k--) {
        uint32_t px = pr(&x[c]), py = pr(&y[c]); int b = rc_bit(&s->rc, v >> k & 1, (px + 3 * py) >> 2);
        P *q[2] = { &x[c], &y[c] };
        for (int j = 0; j < 2; j++) if (b) { q[j]->a += (65535 - q[j]->a) >> (4 - j); q[j]->b += (65535 - q[j]->b) >> (7 - 2 * j); }
            else { q[j]->a -= q[j]->a >> (4 - j); q[j]->b -= q[j]->b >> (7 - 2 * j); }
        c = c * 2 + (uint32_t)b;
    }
    return (uint8_t)c;
}
/* value >= 1 as (floor log2, mantissa): the class by a bit tree, top 3 mantissa bits adaptive, the rest flat */
static uint32_t num(S *s, uint32_t v, P *cls, P (*x)[8]) {
    int e = 0; if (!s->rc.dec) e = 31 - __builtin_clz(v);
    e = (int)(tree(s, (uint32_t)e, cls, 5) - 32);
    int hi = e < 3 ? e : 3; uint32_t r = tree(s, (v >> (e - hi)) & ((1u << hi) - 1), x[e], hi);
    for (int k = e - hi - 1; k >= 0; k--) r = r * 2 + (uint32_t)rc_bit(&s->rc, v >> k & 1, 32768);
    return r;
}
static uint32_t dist(S *s, uint32_t d, int lc) {             /* reference: repeat index or explicit distance */
    int i = 3; if (!s->rc.dec) for (i = 0; i < 3 && s->r[i] != d; i++) {}
    int j = 0; while (j < 3 && !bitp(s, i == j, &s->m->rep[j])) j++;
    if (j < 3) d = s->r[j];
    else {
        int e = 0; uint32_t sl = 0;
        if (!s->rc.dec) { e = 31 - __builtin_clz(d); sl = (uint32_t)e * 2 + (e ? d >> (e - 1) & 1 : 0); }
        sl = tree(s, sl, s->m->slot[lc], 6) - 64; e = (int)(sl >> 1); uint32_t v = e ? 2 | (sl & 1) : 1;
        if (e > 31) die("corrupt distance");
        int k = e - 2; for (; k >= 4; k--) v = v * 2 + (uint32_t)rc_bit(&s->rc, d >> k & 1, 32768);
        if (k >= 0) { uint32_t t = tree(s, d & ((2u << k) - 1), s->m->low[sl], k + 1); v = v << (k + 1) | (t - (2u << k)); }
        d = v; j = 2;
    }
    for (; j; j--) s->r[j] = s->r[j - 1];
    return s->r[0] = d;
}
static int cls(uint8_t c) { return c <= ' ' ? 0 : c >= '0' && c <= '9' ? 1 : (c | 32) >= 'a' && (c | 32) <= 'z' ? 2 : 3; }
enum { LIT, COPY, ALIGN };
typedef struct { uint8_t op, anchor; uint32_t len, d; } Op;
static void code_op(S *s, Op *o) {                           /* one op in either direction; s->buf is filled when decoding */
    Model *m = s->m; int dec = s->rc.dec;
    acct(s, K_FLAG); int nl = bitp(s, o->op != LIT, &m->op[s->last][0]);
    if (!nl) { acct(s, K_LIT); s->cnt[K_LIT]++; uint8_t v = lit(s, s->buf[s->pos]); if (dec) s->buf[s->pos] = v; s->pos++; s->last = 0; return; }
    int al = bitp(s, o->op == ALIGN, &m->op[s->last][1]), ak = al ? K_ROP : o->anchor ? K_ALEN : K_CLEN;
    acct(s, ak); s->cnt[ak]++; uint32_t min = al ? 1 : LMIN, l = num(s, o->len - min + 1, m->len[al], m->lx[al]) + min - 1;
    acct(s, ak + 1); s->cnt[ak + 1]++; uint32_t d = dist(s, o->d, al ? 3 : l < 6 ? 0 : l < 32 ? 1 : 2);
    if (!d || d > s->pos || l > s->n - s->pos) die("corrupt op");
    if (!al) { if (dec) for (uint32_t i = 0; i < l; i++) s->buf[s->pos + i] = s->buf[s->pos + i - d]; s->pos += l; s->last = 1; return; }
    for (uint32_t h = 0; l--; s->pos++) {
        uint8_t e = s->buf[s->pos - d]; acct(s, K_RFLAG); s->cnt[K_RFLAG]++;
        int miss = bitp(s, s->buf[s->pos] != e, &m->hit[h & 15][cls(e)]); h = h * 2 + (uint32_t)miss;
        if (!miss) { if (dec) s->buf[s->pos] = e; continue; }
        acct(s, K_RMISS); s->cnt[K_RMISS]++; uint8_t v = lit(s, s->buf[s->pos]); if (dec) s->buf[s->pos] = v;
    }
    s->last = 2;
}

/* ---- parser: prices are the adaptive state at the start of each segment, so the parse is approximate, the bytes real */
static float cp(const P *p, int bit) { uint32_t v = pr(p) >> 4; return g_cost[bit ? v : 4096 - v]; }
static float tcost(const P *p, uint32_t v, int k) { float f = 0; uint32_t c = 1; while (k--) { int b = v >> k & 1; f += cp(&p[c], b); c = c * 2 + (uint32_t)b; } return f; }
static float ncost(uint32_t v, const P *c, P (*x)[8]) { int e = 31 - __builtin_clz(v), hi = e < 3 ? e : 3; return tcost(c, (uint32_t)e, 5) + tcost(x[e], (v >> (e - hi)) & ((1u << hi) - 1), hi) + (float)(e - hi); }
static float dcost(const Model *m, uint32_t d, int lc) { int e = 31 - __builtin_clz(d); return cp(&m->rep[0], 0) + cp(&m->rep[1], 0) + cp(&m->rep[2], 0) + tcost(m->slot[lc], (uint32_t)e * 2 + (e ? d >> (e - 1) & 1 : 0), 6) + (e > 1 ? (float)(e - 1) : 0); }
static float litcost(const Model *m, const uint8_t *b, size_t i) {
    uint8_t c1 = i ? b[i - 1] : 0, c2 = i > 1 ? b[i - 2] : 0; uint32_t c = 1; float f = 0; const P *x = m->o1[c1], *y = m->o2[o2h(c1, c2)];
    for (int k = 7; k >= 0; k--) { int bit = b[i] >> k & 1; uint32_t v = (pr(&x[c]) + 3 * pr(&y[c])) >> 6; f += g_cost[bit ? v : 4096 - v]; c = c * 2 + (uint32_t)bit; }
    return f;
}
typedef struct { float c; uint32_t len, d, r[3]; uint8_t op; } Node;
typedef struct { uint32_t *head, *prev; size_t ins; const uint8_t *b; size_t n; } Mf;
enum { HB = 20 };
static uint32_t h4(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v * 2654435761u >> (32 - HB); }
static void mf_to(Mf *f, size_t i) { for (; f->ins < i && f->ins + 4 <= f->n; f->ins++) { uint32_t h = h4(f->b + f->ins); f->prev[f->ins] = f->head[h]; f->head[h] = (uint32_t)f->ins + 1; } }
static void upd(Node *t, float c, const Node *fr, int op, uint32_t len, uint32_t d) {
    if (c >= t->c) return;
    t->c = c; t->op = (uint8_t)op; t->len = len; t->d = d;
    int j = 0; if (op == LIT) { memcpy(t->r, fr->r, sizeof t->r); return; }
    while (j < 2 && fr->r[j] != d) j++;
    t->r[0] = d; for (int k = 1; k < 3; k++) t->r[k] = fr->r[k <= j ? k - 1 : k];
}
static void parse(S *s, Mf *f, size_t a, size_t e, uint32_t dnext, int align) {
    static Node nd[NOPS + 1]; static Op ops[NOPS]; const uint8_t *b = s->buf; Model *m = s->m;
    while (a < e) {
        size_t L = e - a < NOPS ? e - a : NOPS; for (size_t i = 1; i <= L; i++) nd[i].c = 1e30f;
        nd[0].c = 0; memcpy(nd[0].r, s->r, sizeof s->r); size_t stop = L;
        uint32_t dg[2] = { s->r[0], dnext }; float run[2] = { 1e30f, 1e30f }; uint32_t rs[2] = { 0, 0 };
        float fl = cp(&m->op[0][0], 0), fm = cp(&m->op[0][0], 1), fc = fm + cp(&m->op[0][1], 0), fa = fm + cp(&m->op[0][1], 1);
        for (size_t i = 0; i < stop; i++) {
            size_t p = a + i, mx = stop - i; float c0 = nd[i].c, lc = litcost(m, b, p);
            mf_to(f, p); upd(&nd[i + 1], c0 + fl + lc, &nd[i], LIT, 1, 0);
            if (align) for (int g = 0; g < 2; g++) {         /* one open ALIGN run per diagonal: extend or restart here */
                uint32_t d = dg[g]; if (!d || d > p || (g && d == dg[0])) { run[g] = 1e30f; continue; }
                float en = c0 + fa + 5 + (g ? 6.0f : d == nd[i].r[0] ? cp(&m->rep[0], 1) : 4.0f);
                if (en < run[g]) { run[g] = en; rs[g] = (uint32_t)i; }
                run[g] += b[p] == b[p - d] ? 0.25f : 2.0f + lc;
                upd(&nd[i + 1], run[g], &nd[rs[g]], ALIGN, (uint32_t)i + 1 - rs[g], d);
            }
            uint32_t best = LMIN - 1;
            for (int j = 0; j < 3; j++) {
                uint32_t d = nd[i].r[j], l = 0; if (!d || d > p) continue;
                while (l < mx && b[p + l] == b[p + l - d]) l++;
                float dc = 0; for (int q = 0; q < j; q++) dc += cp(&m->rep[q], 0);
                dc += cp(&m->rep[j], 1);
                for (uint32_t q = LMIN; q <= l; q++) upd(&nd[i + q], c0 + fc + dc + ncost(q - LMIN + 1, m->len[0], m->lx[0]), &nd[i], COPY, q, d);
                if (l > best) best = l;
            }
            if (p + 4 <= f->n) for (uint32_t c = f->head[h4(b + p)], k = DEPTH; c && k; k--, c = f->prev[c - 1]) {
                uint32_t q = c - 1, l = 0; if (q >= p) continue;     /* trimmed ops leave later positions indexed */
                while (l < mx && b[p + l] == b[q + l]) l++;
                if (l <= best) continue;
                uint32_t d = (uint32_t)p - q;
                for (uint32_t z = best + 1; z <= l; z++) upd(&nd[i + z], c0 + fc + dcost(m, d, z < 6 ? 0 : z < 32 ? 1 : 2) + ncost(z - LMIN + 1, m->len[0], m->lx[0]), &nd[i], COPY, z, d);
                best = l; if (l >= NICE) break;
            }
            if (best >= NICE) { stop = i + best; break; }    /* commit long matches */
        }
        size_t k = 0; for (size_t i = stop; i; i -= nd[i].len) { ops[k].op = nd[i].op; ops[k].anchor = 0; ops[k].len = nd[i].len; ops[k++].d = nd[i].d; }
        if (stop == L && a + L < e && k > 1) { size_t cut = 0; while (k > 1 && cut < 64 && ops[0].len < 64) {   /* re-decide short ops cut off by the segment end */ cut += ops[0].len; memmove(ops, ops + 1, --k * sizeof *ops); } }
        while (k) code_op(s, &ops[--k]);
        a = s->pos;
    }
}
static S *newS(uint8_t *buf, size_t n) {
    S *s = xalloc(sizeof *s); s->m = xalloc(sizeof *s->m); P *p = (P *)s->m;
    for (size_t i = 0; i < sizeof *s->m / sizeof *p; i++) p[i].a = p[i].b = 32768;
    s->buf = buf; s->n = n; s->r[0] = 1; s->r[1] = 4; s->r[2] = 8; return s;
}
int main(int c, char **v) {
    if (c < 4) die("usage: twostage c|d IN OUT [-a0] [-r0] [-b BYTES]");
    size_t n; uint8_t *in = slurp(v[2], &n); cost_init(); clock_t t0 = clock();
    if (v[1][0] == 'd') {
        if (n < 8 || memcmp(in, "G2S1", 4)) die("not a G2S1 file");
        size_t raw = 0; for (int i = 0; i < 4; i++) raw |= (size_t)in[4 + i] << 8 * i;
        S *s = newS(xalloc(raw + 1), raw); rc_dec_init(&s->rc, in + 8, n - 8); Op o = { 0, 0, 0, 0 };
        while (s->pos < raw) { code_op(s, &o); if (s->rc.n > s->rc.cap + 8) die("truncated"); }
        spit(v[3], s->buf, raw); fprintf(stderr, "decode %.2fs\n", (double)(clock() - t0) / CLOCKS_PER_SEC); return 0;
    }
    if (n >> 31) die("input too large");
    int anchors = 1, align = 1; uint32_t minlen = 48; size_t mark = 0, atmark = 0;
    for (int i = 4; i < c; i++) { if (!strcmp(v[i], "-a0")) anchors = 0; else if (!strcmp(v[i], "-r0")) align = 0; else if (!strcmp(v[i], "-l") && i + 1 < c) minlen = (uint32_t)atoi(v[++i]); else if (!strcmp(v[i], "-b") && i + 1 < c) mark = strtoull(v[++i], 0, 10); else die("bad option"); }
    size_t na = 0, covered = 0; Anchor *a = anchors ? find_anchors(in, n, minlen, &na) : 0;
    S *s = newS(in, n); rc_enc_init(&s->rc);
    Mf f = { xalloc((size_t)4 << HB), xalloc((n + 1) * 4), 0, in, n };
    for (size_t i = 0; i <= na; i++) {
        size_t e = i < na ? a[i].dst : n; uint32_t dn = i < na ? a[i].dst - a[i].src : 0;
        if (mark && s->pos < mark && e >= mark) { parse(s, &f, s->pos, mark, 0, align); atmark = s->rc.n; }
        parse(s, &f, s->pos, e, dn, align);
        if (i < na) { Op o = { COPY, 1, a[i].len, dn }; covered += o.len; code_op(s, &o); if (mark && !atmark && s->pos >= mark) atmark = s->rc.n; }
    }
    rc_enc_end(&s->rc);
    uint8_t *o = xalloc(s->rc.n + 8); memcpy(o, "G2S1", 4); for (int i = 0; i < 4; i++) o[4 + i] = (uint8_t)(n >> 8 * i);
    memcpy(o + 8, s->rc.b, s->rc.n); spit(v[3], o, s->rc.n + 8);
    double sum = 0; fprintf(stderr, "in %zu out %zu initial-part %zu anchors %zu covered %.2f%% encode %.2fs\n", n, s->rc.n + 8, atmark, na, n ? 100.0 * covered / n : 0, (double)(clock() - t0) / CLOCKS_PER_SEC);
    for (int i = 0; i < K_N; i++) { sum += s->bits[i] / 8; fprintf(stderr, "  %-30s n=%-9zu %10.0f bytes\n", kname[i], s->cnt[i], s->bits[i] / 8); }
    fprintf(stderr, "  accounted %.0f, header 8, coder overhead %.0f\n", sum, (double)s->rc.n - sum); return 0;
}
