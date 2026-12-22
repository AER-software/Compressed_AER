/* Context-mixing testbed for the structure experiments (tasks 2 and 3). Real bytes: encoder and decoder share code_byte().
 *   cm c IN OUT [-x MASK] [-m N] [-A MIN] [-M BITS] [-k CLASS.csv]      cm d IN OUT
 *   -x  structural contexts, OR of: 1 field, 2 column, 4 template, 8 delta, 16 path, 32 indent, 64 lane, 128 key
 *   -m  match model: 0 drop on mismatch, 1 keep the diagonal (substitution only), 2 edit-aware realignment,
 *       3 = 2 + line hypotheses, +4 adds the aligned old byte as a context (5 = 1+4, 7 = 3+4)
 *   -A  remove anchors of at least MIN bytes first (0 = off), -M log2 slots per context (default 19 = 16 MiB each)
 * Options are stored in the header. shortcut: tables are built with double exp(), so archives are only portable between
 * machines with the same libm; an integer table is needed before any of this reaches the product. */
#include "anchor.h"
#include <time.h>

/* ---- numeric helpers: stretch domain is ln(p/(1-p))*256 */
static uint16_t sq_t[8192]; static int16_t st_t[4096]; static uint8_t stq[4096];
static int sq(int x) { return sq_t[x < -4096 ? 0 : x > 4095 ? 8191 : x + 4096]; }     /* -> 16-bit probability */
static int st(uint32_t p16) { return st_t[p16 >> 4]; }
static void tables(void) {
    for (int i = 0; i < 8192; i++) { double p = 65536 / (1 + exp(-(i - 4096) / 256.0)); sq_t[i] = (uint16_t)(p < 1 ? 1 : p > 65535 ? 65535 : p); }
    for (int i = 0; i < 4096; i++) { double p = (i + 0.5) / 4096; int s = (int)lrint(log(p / (1 - p)) * 256); st_t[i] = (int16_t)s; int q = (s + 2304) * 32 / 4608; stq[i] = (uint8_t)(q < 0 ? 0 : q > 31 ? 31 : q); }
}
/* adaptive probability: 22-bit p, 10-bit count */
static uint16_t rec[1024];
static void sm_up(uint32_t *s, int y, uint32_t lim) { uint32_t n = *s & 1023; int32_t p = (int32_t)(*s >> 10); p += (int32_t)((int64_t)((y << 22) - y - p) * rec[n] >> 16); *s = (uint32_t)p << 10 | (n < lim ? n + 1 : n); }
static uint32_t sm_p(uint32_t s) { return s >> 16; }

enum { MAXC = 24, MAXI = 64, NSET = 4 };
typedef struct { int32_t x[MAXI], w[NSET][1024][MAXI], w2[256][NSET]; int n, sel[NSET], o[NSET], p[NSET], sel2, pf; } Mix;
static int dot(const int32_t *x, const int32_t *w, int n) { int32_t s = 0; for (int i = 0; i < n; i++) s += x[i] * (w[i] >> 2) >> 8; return s >> 6; }
static void train(const int32_t *x, int32_t *w, int n, int e) { for (int i = 0; i < n; i++) w[i] += (x[i] * e + (1 << 13)) >> 14; }
static int clampst(int v) { return v < -2900 ? -2900 : v > 2900 ? 2900 : v; }

typedef struct {
    uint32_t ptr, len;                                       /* baseline match */
    uint32_t ap, alen, hist; int rec_on; uint32_t w, t, j, diag, line0; uint8_t S[2][272]; int cur, lh; uint32_t conf;
} Mm;
typedef struct {
    Rc rc; uint8_t *buf; size_t pos, n; int xmask, mm, slots, minlen;
    int nc; uint16_t *tab[MAXC], *cell[MAXC]; uint32_t ctx[MAXC], (*sm)[512]; uint32_t c4, c8, c0; int bit;
    uint32_t o0[256]; Mix mx; uint32_t *apm1, *apm2; uint32_t msm[2][4096]; uint32_t *hl, *hs; Mm m;
    /* line structure */
    uint32_t ls, pls, col, field, fhash, skel, num, word, pword, tok, key, str, ind, pind, inind, rp, cmp, oldrun, *tt; int inq;
    uint32_t prob[1024]; double bits[16]; size_t cnt[16]; double near[3]; size_t nearn[3]; uint8_t *cls;
} C;

static uint32_t hx(uint32_t a, uint32_t b) { uint32_t h = a * 0x2F0B4C47u + b * 0x9E3779B1u + 0x1234567u; h ^= h >> 15; h *= 0x85EBCA6Bu; return h ^ h >> 13; }
static int isd(int c) { return c >= '0' && c <= '9'; }
static int isal(int c) { return ((c | 32) >= 'a' && (c | 32) <= 'z') || c >= 128 || c == '_'; }
static int ishex(int c) { return isd(c) || ((c | 32) >= 'a' && (c | 32) <= 'f'); }

/* ---- match model */
enum { WN = 256, WBACK = 96, LONGM = 12, SHORTM = 5, LOCK = 16, HM = 20 };
static uint32_t hash_back(const uint8_t *b, size_t i, int k) { uint32_t h = 0; while (k--) h = (h + b[i - 1 - (size_t)k] + 1) * 0x2F0B4C47u; return (h ^ h >> 15) * 0x9E3779B1u >> (32 - HM); }
static uint32_t verify(const uint8_t *b, uint32_t q, size_t i, uint32_t cap) { uint32_t l = 0; while (l < cap && l < q && b[q - 1 - l] == b[i - 1 - l]) l++; return l; }
static void rec_start(C *s, uint32_t j) {                    /* the old byte at j did not appear; look for the edit that explains it */
    Mm *m = &s->m; m->rec_on = 1; m->t = 0; m->j = j; m->w = j > WBACK ? j - WBACK : 0; m->diag = j; m->cur = 0; memset(m->S, 0, sizeof m->S);
    m->line0 = j; while (m->line0 && j - m->line0 < 400 && s->buf[m->line0 - 1] != '\n') m->line0--;
}
static uint32_t next_line(const C *s, uint32_t p) { uint32_t e = p + 400; while (p < e && p + 1 < s->pos && s->buf[p] != '\n') p++; return p + 1; }
static void rec_step(C *s, uint8_t c) {
    Mm *m = &s->m; const uint8_t *o = s->buf + m->w; uint8_t *a = m->S[m->cur], *b = m->S[m->cur ^= 1];
    /* S[k+1]: evidence that the last new byte is aligned with o[k]. Runs add 1, a substitution keeps a quarter.
     * o[k] never reaches unwritten bytes: the window is clipped to the current position below. */
    int lim = (int)(s->pos - m->w < WN ? s->pos - m->w : WN);
    for (int k = 0; k < WN; k++) { uint8_t v = a[k]; uint8_t hit = (uint8_t)(v + (v < 60)), mi = v >> 2; b[k + 1] = o[k] == c ? hit : mi; }
    int best = 0; for (int k = 0; k < WN; k++) if (b[k + 1] > best) best = b[k + 1];
    m->t++; m->diag++;
    uint32_t dk = m->diag - m->w; int pick = -1, bs = -1000;
    if (best) for (int k = 0; k < lim; k++) if (b[k + 1] == best) { int d = (int)dk - 1 - k; d = d < 0 ? -d : d; if (-d > bs) { bs = -d; pick = k; } }
    m->conf = (uint32_t)best;
    if (best >= 2) m->ap = m->w + (uint32_t)pick + 1; else m->ap = m->diag;
    if ((s->mm & 3) == 3 && c == '\n' && best < 8) {         /* fresh line: old line again (insert) or the one after it (replace) */
        m->ap = m->lh >= 0 ? m->line0 : next_line(s, m->j); m->conf = m->lh >= 0 ? 61 : 62;
    }
    if (best >= LOCK) { m->rec_on = 0; m->alen = (uint32_t)best; uint32_t nl = next_line(s, m->j); if (m->ap > m->line0) m->lh += m->ap - m->line0 < nl - m->line0 ? 1 : -1; m->lh = m->lh > 3 ? 3 : m->lh < -4 ? -4 : m->lh; }
    else if (m->t > 600) { m->rec_on = 0; m->ap = 0; m->alen = 0; }
}
static void match_update(C *s, uint8_t c) {                  /* buf[pos-1] == c already */
    Mm *m = &s->m; size_t i = s->pos; const uint8_t *b = s->buf;
    if (m->ptr && b[m->ptr] == c) { m->ptr++; m->len++; } else { m->ptr = 0; m->len = 0; }
    if (i >= LONGM) {
        uint32_t *hl = &s->hl[hash_back(b, i, LONGM)], *hs = &s->hs[hash_back(b, i, SHORTM)];
        if (!m->ptr) {
            uint32_t q = *hl, l = q ? verify(b, q, i, 64) : 0; if (l < LONGM) { q = *hs; l = q ? verify(b, q, i, 64) : 0; }
            if (l >= SHORTM) { m->ptr = q; m->len = l; }
        }
        *hl = *hs = (uint32_t)i;
    }
    int v = s->mm & 3; if (!v) return;
    if (m->ap) {
        int hit = b[m->ap] == c; m->hist = m->hist << 1 | (uint32_t)!hit;
        if (v == 1) { m->ap++; if (hit) m->alen++; else { m->alen = 0; if (__builtin_popcount(m->hist & 0xFFFF) > 8) m->ap = 0; } }
        else if (m->rec_on) rec_step(s, c);
        else if (hit) { m->ap++; m->alen++; }
        else { uint32_t j = m->ap; rec_start(s, j); m->alen = 0; rec_step(s, c); }
        if (m->ap >= i) { m->ap = 0; m->rec_on = 0; }
    }
    if (m->ptr && m->ptr != m->ap && (!m->ap ? m->len >= LONGM : (m->rec_on || (v == 1 && m->alen < LOCK)) && m->len >= 20 + (v == 1 ? 0 : 4))) {
        m->ap = m->ptr; m->alen = m->len; m->rec_on = 0; m->hist = 0;
    }
}
/* ---- line structure, updated for every byte including copied ones */
static void line_update(C *s, uint8_t c) {
    s->c8 = s->c8 << 8 | s->c4 >> 24; s->c4 = s->c4 << 8 | c;
    if (isal(c)) s->word = hx(s->word, c | 32u); else if (s->word) { s->pword = s->word; s->word = 0; }
    if (c <= ' ' || c == '"' || c == '\'' || c == '(' || c == '=') s->tok = 0; else s->tok = hx(s->tok, c);
    if (c == '"') { s->inq ^= 1; if (s->inq) s->str = 0; } else if (s->inq) s->str = hx(s->str, c); else if (c == ':') s->key = s->str;
    int coll = isd(c) || (s->num && ishex(c));
    if (coll) {
        if (s->rp) { uint8_t o = s->buf[s->rp]; if (!s->cmp && o != c) s->cmp = !ishex(o) ? 3 : c == o + 1 ? 4 : c > o ? 1 : 2; else if (s->cmp && s->cmp < 9) s->cmp = s->cmp > 4 ? s->cmp : s->cmp + 4; s->rp++; }
        if (!s->num) s->skel = hx(s->skel, '0');
        s->num++;
    } else { s->num = 0; s->skel = hx(s->skel, c); }
    if (c == '\n') { s->pls = s->ls; s->ls = (uint32_t)s->pos; s->col = 0; s->field = 0; s->fhash = 0; s->skel = 0; s->pind = s->ind; s->ind = 0; s->inind = 1; s->inq = 0; s->str = s->key = 0; }
    else {
        s->col++; if (s->inind) { if (c == ' ') s->ind++; else if (c == '\t') s->ind += 8; else s->inind = 0; }
        if (!isal(c) && !isd(c) && c != '.' && c != '-') { s->field++; s->fhash = 0; } else s->fhash = hx(s->fhash, c);
    }
    if (!s->num) {                                           /* previous record that had the same digit-collapsed line prefix */
        uint32_t *e = &s->tt[hx(s->skel, 77) >> (32 - 20)]; s->rp = *e; *e = (uint32_t)s->pos; s->cmp = 0; s->oldrun = 0;
        if (s->rp) while (s->oldrun < 40 && s->rp + s->oldrun < s->pos && isd(s->buf[s->rp + s->oldrun])) s->oldrun++;
    }
}
static void contexts(C *s) {
    int k = 0; uint32_t c4 = s->c4, x = (uint32_t)s->xmask; uint32_t *c = s->ctx;
    c[k++] = c4 & 0xFF; c[k++] = c4 & 0xFFFF; c[k++] = c4 & 0xFFFFFF; c[k++] = c4; c[k++] = hx(c4, s->c8 & 0xFFFF);
    c[k++] = hx(s->word, c4 & 0xFF); c[k++] = hx(hx(s->word, s->pword), isal((int)(c4 & 255)) ? 0 : c4 & 0xFF);
    uint32_t o = s->rp ? s->buf[s->rp] : 0, o1 = s->rp && s->rp + 1 < s->pos ? s->buf[s->rp + 1] : 0;
    if (x & 1) c[k++] = hx(s->field, s->fhash);
    if (x & 2) c[k++] = hx(s->col, s->pls + s->col < s->ls ? s->buf[s->pls + s->col] : 256u);
    if (x & 4) c[k++] = hx(s->skel, s->num);
    if (x & 8) c[k++] = hx(o << 8 | o1, s->cmp << 8 | (s->num ? 1u : 0) | (s->oldrun - s->num == 1 ? 2u : 0));
    if (x & 16) c[k++] = s->tok;
    if (x & 32) c[k++] = hx(s->ind << 8 | s->pind, s->inind ? 1u : c4 & 0xFF);
    if (x & 64) c[k++] = hx(s->num << 8 | s->oldrun, isd((int)(c4 & 255)) ? c4 & 0xFF : 0u);
    if (x & 128) c[k++] = hx(s->key, s->str);
    if (s->mm & 4) { uint32_t a = s->m.ap; c[k++] = a ? hx((uint32_t)s->buf[a] << 8 | s->buf[a - 1], (c4 & 0xFF) | 0x100u) : 0; }
    for (int i = 0; i < k; i++) c[i] = hx(c[i], (uint32_t)i + 1);
    s->nc = k;
}
static void find_cells(C *s, uint32_t nib) {                 /* slot = 16 cells: check + 15 nibble nodes; cell = 12-bit p, 4-bit count */
    uint32_t mask = (1u << s->slots) - 1;
    for (int i = 0; i < s->nc; i++) {
        uint32_t h = nib ? hx(s->ctx[i], nib) : s->ctx[i], ix = h & mask; uint16_t ck = (uint16_t)(h >> 16 | 1), *a = s->tab[i] + (size_t)ix * 16, *b = s->tab[i] + (size_t)(ix ^ 1) * 16;
        if (a[0] != ck) { if (b[0] == ck) a = b; else { if ((b[1] & 15) < (a[1] & 15)) a = b; a[0] = ck; for (int k = 1; k < 16; k++) a[k] = 0x8000; } }
        s->cell[i] = a;
    }
}
static const uint16_t rate[16] = { 32768, 21845, 16384, 13107, 10922, 9362, 8192, 7281, 6553, 5957, 5461, 5041, 4681, 4369, 4096, 3400 };
static int match_input(C *s, int which, uint32_t ptr, uint32_t cx, uint32_t **sm) {
    uint32_t e = ptr ? s->buf[ptr] | 256u : 0; *sm = 0;
    if (!ptr || (e >> (8 - s->bit)) != s->c0) return 0;
    *sm = &s->msm[which][(cx & 511) << 3 | (uint32_t)s->bit]; int p = st(sm_p(**sm)); return e >> (7 - s->bit) & 1 ? p : -p;
}
static uint8_t code_byte(C *s, uint8_t c) {
    contexts(s); s->c0 = 1; Mix *m = &s->mx; Mm *q = &s->m;
    uint32_t l = q->len, cxa = !l ? 0 : l < 16 ? l : l < 32 ? 16 + (l - 16) / 4 : l < 64 ? 20 + (l - 32) / 8 : l < 512 ? 24 + (l - 64) / 64 : 31, al = q->alen, cxb;
    if (q->rec_on) cxb = 256 | (q->conf & 63) << 2 | (q->hist & 3); else cxb = (al < 16 ? al : al < 64 ? 16 + (al - 16) / 8 : al < 512 ? 22 + (al - 64) / 64 : 30) << 3 | (q->hist >> 1 & 7);
    int agree = q->ptr && q->ap ? (s->buf[q->ptr] == s->buf[q->ap] ? 1 : 2) : q->ap ? 3 : 0;
    for (s->bit = 0; s->bit < 8; s->bit++) {
        if (!(s->bit & 3)) find_cells(s, s->bit ? s->c0 : 0);
        uint32_t nd = s->bit < 4 ? s->c0 : (1u << (s->bit - 4)) | (s->c0 & ((1u << (s->bit - 4)) - 1)), *sa, *sb, *used[MAXC]; int n = 0;
        for (int i = 0; i < s->nc; i++) {
            uint16_t v = s->cell[i][nd]; used[i] = &s->sm[i][(v & 15u) << 5 | stq[v >> 4]];
            if (v & 15) { m->x[n++] = st(sm_p(*used[i])); m->x[n++] = ((v >> 4) - 2048) * ((v & 15) + 2) >> 5; } else { m->x[n++] = 0; m->x[n++] = 0; }
        }
        m->x[n++] = st(sm_p(s->o0[s->c0])); m->x[n++] = 256;
        int pa = match_input(s, 0, q->ptr, cxa, &sa); m->x[n++] = pa; m->x[n++] = sa ? (pa > 0 ? 1 : -1) * (int)(l < 32 ? l * 16 : 512) : 0;
        int pb = 0; sb = 0; if (s->mm & 3) { pb = match_input(s, 1, q->ap, cxb, &sb); m->x[n++] = pb; }
        m->n = n; m->sel[0] = (int)s->c0; m->sel[1] = (int)((sa ? cxa : 0) << 2 | (uint32_t)(sb ? agree : 0));
        m->sel[2] = (int)(s->c4 & 0xFF) | (s->num ? 256 : 0) | (s->cmp ? 512 : 0); m->sel[3] = s->bit | (s->col < 15 ? (int)s->col : 15) << 3 | (s->inind ? 128 : 0) | (sb ? q->rec_on ? 256 : 512 : 0);
        for (int k = 0; k < NSET; k++) { m->o[k] = clampst(dot(m->x, m->w[k][m->sel[k]], n)); m->p[k] = sq(m->o[k]); }
        int32_t *w2 = m->w2[s->c0]; int o = clampst(dot(m->o, w2, NSET)), p = sq(o);
        int ix = (o + 2900) * 32 / 5801, fr = (o + 2900) * 32 % 5801 * 256 / 5801;
        uint32_t *a1 = &s->apm1[((s->c4 & 0xFF) << 8 | s->c0) * 33 + (uint32_t)ix], *a2 = &s->apm2[(hx(s->c4 & 0xFFFFFF, s->c0) >> 16) * 33 + (uint32_t)ix];
        uint32_t p1 = (sm_p(a1[0]) * (uint32_t)(256 - fr) + sm_p(a1[1]) * (uint32_t)fr) >> 8, p2 = (sm_p(a2[0]) * (uint32_t)(256 - fr) + sm_p(a2[1]) * (uint32_t)fr) >> 8;
        uint32_t f = ((uint32_t)p * 2 + p1 + p2) >> 2; f = f < 3 ? 3 : f > 65533 ? 65533 : f;
        int y = rc_bit(&s->rc, c >> (7 - s->bit) & 1, f);
        for (int k = 0; k < NSET; k++) train(m->x, m->w[k][m->sel[k]], n, ((y << 16) - m->p[k]) >> 5);
        train(m->o, w2, NSET, ((y << 16) - p) >> 7);
        for (int i = 0; i < s->nc; i++) {
            uint16_t *v = &s->cell[i][nd]; int pv = *v >> 4, ct = *v & 15; sm_up(used[i], y, 255);
            pv += ((y ? 4095 : 0) - pv) * (int)rate[ct] / 65536; if (ct < 15) ct++; *v = (uint16_t)(pv << 4 | ct);
        }
        sm_up(&s->o0[s->c0], y, 255); sm_up(fr < 128 ? a1 : a1 + 1, y, 255); sm_up(fr < 128 ? a2 : a2 + 1, y, 255);
        if (sa) sm_up(sa, pa == 0 ? y == (int)(s->buf[q->ptr] >> (7 - s->bit) & 1) : (y == (s->buf[q->ptr] >> (7 - s->bit) & 1)), 1023);
        if (sb) sm_up(sb, y == (s->buf[q->ap] >> (7 - s->bit) & 1), 1023);
        s->c0 = s->c0 * 2 + (uint32_t)y;
    }
    return (uint8_t)s->c0;
}
static void advance(C *s, uint8_t c) { s->buf[s->pos++] = c; match_update(s, c); line_update(s, c); }
/* anchor list numbers: Elias-gamma shaped, adaptive class, flat mantissa below the top 2 bits */
static uint32_t num(C *s, uint32_t v, uint32_t *t) {
    int e = s->rc.dec ? 0 : 31 - __builtin_clz(v), c = 1;
    for (int k = 4; k >= 0; k--) { int b = rc_bit(&s->rc, e >> k & 1, sm_p(t[c]) < 64 ? 64 : sm_p(t[c]) > 65400 ? 65400 : sm_p(t[c])); sm_up(&t[c], b, 30); c = c * 2 + b; }
    e = c - 32; uint32_t r = 1; for (int k = e - 1; k >= 0; k--) r = r * 2 + (uint32_t)rc_bit(&s->rc, v >> k & 1, 32768);
    return r;
}
static C *newC(uint8_t *buf, size_t n, int x, int mm, int slots, int minlen) {
    C *s = xalloc(sizeof *s); s->buf = buf; s->n = n; s->xmask = x; s->mm = mm; s->slots = slots; s->minlen = minlen; tables();
    for (int i = 0; i < 1024; i++) rec[i] = (uint16_t)(65536 / (i + 1.5));
    contexts(s); s->sm = xalloc(MAXC * sizeof *s->sm);
    for (int i = 0; i < s->nc; i++) { s->tab[i] = xalloc((size_t)32 << slots); for (int j = 0; j < 512; j++) { int q = j & 31; s->sm[i][j] = (uint32_t)sq((q * 4608 + 2304) / 32 - 2304) << 16; } }
    for (int i = 0; i < 256; i++) s->o0[i] = 1u << 31;
    for (int i = 0; i < 1024; i++) s->prob[i] = 1u << 31;
    for (int i = 0; i < 4096; i++) s->msm[0][i] = s->msm[1][i] = 3u << 30;
    s->apm1 = xalloc(65536 * 33 * 4); s->apm2 = xalloc(65536 * 33 * 4); for (size_t i = 0; i < 65536 * 33; i++) s->apm1[i] = s->apm2[i] = (uint32_t)sq((int)(i % 33) * 5801 / 32 - 2900) << 16;
    for (int k = 0; k < NSET; k++) for (int i = 0; i < 1024; i++) for (int j = 0; j < MAXI; j++) s->mx.w[k][i][j] = j & 1 ? 0 : 14000;
    for (int i = 0; i < 256; i++) for (int j = 0; j < NSET; j++) s->mx.w2[i][j] = 65536 / NSET;
    s->hl = xalloc((size_t)4 << HM); s->hs = xalloc((size_t)4 << HM); s->tt = xalloc((size_t)4 << 20); return s;
}
/* ---- byte classes for the residual report, encoder side statistics only */
static const char *const cname[] = { "space/indent", "newline", "timestamp", "hex id", "number", "path", "key", "word", "punctuation", "ansi", "non-ascii", "anchor list" };
static uint8_t *classify(const uint8_t *b, size_t n) {
    uint8_t *k = xalloc(n + 1);
    for (size_t i = 0; i < n;) {
        uint8_t c = b[i]; size_t e = i;
        if (c == 27) { e++; if (e < n && b[e] == '[') { e++; while (e < n && (isd(b[e]) || b[e] == ';')) e++; if (e < n) e++; } memset(k + i, 9, e - i); i = e; continue; }
        if (c == '\n' || c == '\r') { k[i++] = 1; continue; }
        if (c == ' ' || c == '\t') { k[i++] = 0; continue; }
        if (c >= 128 || c < 32) { k[i++] = 10; continue; }
        if (!isal(c) && !isd(c) && c != '/') { k[i++] = 8; continue; }
        int dig = 0, hexonly = 1, slash = 0, sep = 0, alpha = 0;
        while (e < n && (isal(b[e]) || isd(b[e]) || (strchr("/.:-+", b[e]) && b[e] && e + 1 < n && (isal(b[e + 1]) || isd(b[e + 1])))) && b[e] < 128) {
            dig += isd(b[e]); slash += b[e] == '/'; sep += b[e] == ':' || b[e] == '-'; alpha += isal(b[e]); if (isal(b[e]) && !ishex(b[e])) hexonly = 0; e++; }
        if (e == i) { k[i++] = 8; continue; }
        size_t l = e - i; int t = 7;
        if (dig >= 5 && sep && alpha <= 2 && !slash) t = 2; else if (slash && alpha) t = 5; else if (hexonly && dig && alpha && l >= 7) t = 3;
        else if (dig && !alpha) t = 4; else if (e + 1 < n && b[e] == '"' && b[e + 1] == ':') t = 6;
        if (t == 7 && dig) for (size_t j = i; j < e; j++) k[j] = isd(b[j]) ? 4 : isal(b[j]) ? 7 : 8; else memset(k + i, t, l);
        i = e;
    }
    return k;
}
int main(int c, char **v) {
    if (c < 4) die("usage: cm c|d IN OUT [-x MASK] [-m N] [-A MIN] [-M BITS] [-k]");
    size_t n; uint8_t *in = slurp(v[2], &n); clock_t t0 = clock(); int x = 0, mm = 0, A = 0, M = 19;
    if (v[1][0] == 'd') {
        if (n < 12 || memcmp(in, "G3C", 3)) die("not a G3C file");
        size_t raw = 0; for (int i = 0; i < 4; i++) raw |= (size_t)in[8 + i] << 8 * i;
        if (in[7] > 24 || in[7] < 8 || in[4] > 7) die("corrupt header");
        C *s = newC(xalloc(raw + 1024), raw, in[3], in[4], in[7], in[5]); rc_dec_init(&s->rc, in + 12, n - 12);
        while (s->pos < raw) {
            size_t gap = raw - s->pos; uint32_t len = 0, d = 0;
            if (s->minlen) { gap = num(s, 1, s->prob) - 1; len = num(s, 1, s->prob + 64) - 1; if (len) d = num(s, 1, s->prob + 128); }
            if (gap > raw - s->pos || len > raw - s->pos - gap || (len && d > s->pos + gap) || (!gap && !len)) die("corrupt anchor");
            while (gap--) { advance(s, code_byte(s, 0)); if (s->rc.n > s->rc.cap + 8) die("truncated"); }
            while (len--) advance(s, s->buf[s->pos - d]);
        }
        spit(v[3], s->buf, raw); fprintf(stderr, "decode %.2fs\n", (double)(clock() - t0) / CLOCKS_PER_SEC); return 0;
    }
    int rep = 0; if (n >> 31) die("input too large");
    for (int i = 4; i < c; i++) { if (!strcmp(v[i], "-k")) { rep = 1; continue; } if (i + 1 >= c || v[i][0] != '-') die("bad option"); int a = atoi(v[i + 1]);
        switch (v[i++][1]) { case 'x': x = a; break; case 'm': mm = a; break; case 'A': A = a; break; case 'M': M = a; break; default: die("bad option"); } }
    if (x < 0 || x > 255 || mm < 0 || mm > 7 || mm == 4 || M < 8 || M > 24 || (A && A < 32)) die("bad option value");
    uint8_t *buf = xalloc(n + 1024); C *s = newC(buf, n, x, mm, M, A != 0); rc_enc_init(&s->rc); uint8_t *k = classify(in, n);
    size_t na = 0; Anchor *a = A ? find_anchors(in, n, (uint32_t)A, &na) : 0; uint32_t since = 99; size_t cm_bytes = 0;
    for (size_t i = 0; i <= na && s->pos < n; i++) {
        size_t gap = (i < na ? a[i].dst : n) - s->pos; uint32_t len = i < na ? a[i].len : 0;
        if (A) { s->rc.acct = &s->bits[11]; s->cnt[11]++; num(s, (uint32_t)gap + 1, s->prob); num(s, len + 1, s->prob + 64); if (len) num(s, a[i].dst - a[i].src, s->prob + 128); }
        for (; gap; gap--) {
            uint8_t y = in[s->pos]; double b0 = s->bits[k[s->pos]]; s->rc.acct = &s->bits[k[s->pos]]; s->cnt[k[s->pos]]++; int z = since < 8 ? 0 : since < 32 ? 1 : 2;
            uint32_t was = s->m.len; code_byte(s, y); s->near[z] += *s->rc.acct - b0; s->nearn[z]++; advance(s, y); cm_bytes++; since++;
            if (was >= 20 && !s->m.len) since = 0;           /* a long match just broke: how much is spent right after it? */
            else if (was >= 20 && s->m.len < was) since = 0;
        }
        if (len) since = 0;
        while (len--) advance(s, in[s->pos]);
    }
    rc_enc_end(&s->rc); uint8_t *o = xalloc(s->rc.n + 12); memcpy(o, "G3C", 3); o[3] = (uint8_t)x; o[4] = (uint8_t)mm; o[5] = A != 0; o[7] = (uint8_t)M;
    for (int i = 0; i < 4; i++) o[8 + i] = (uint8_t)(n >> 8 * i);
    memcpy(o + 12, s->rc.b, s->rc.n); spit(v[3], o, s->rc.n + 12); double sec = (double)(clock() - t0) / CLOCKS_PER_SEC;
    fprintf(stderr, "in %zu out %zu x %d m %d A %d cm-bytes %zu cpu %.2fs ns/cm-byte %.0f\n", n, s->rc.n + 12, x, mm, A, cm_bytes, sec, cm_bytes ? sec * 1e9 / (double)cm_bytes : 0);
    if (rep) { for (int i = 0; i < 12; i++) fprintf(stderr, "  %-14s %10zu %10.0f bytes %7.3f bpc\n", cname[i], s->cnt[i], s->bits[i] / 8, s->cnt[i] ? s->bits[i] / (double)s->cnt[i] : 0);
        for (int i = 0; i < 3; i++) fprintf(stderr, "  after break %-7s %10zu %10.0f bytes\n", i == 0 ? "0-7" : i == 1 ? "8-31" : "rest", s->nearn[i], s->near[i] / 8); }
    return 0;
}
