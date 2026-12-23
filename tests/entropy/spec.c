/* A second decoder for CM blocks, written from FORMAT.md section 6 and sharing no code with
   src/entropy/cm.c. Both must accept the same payloads and produce the same bytes. Plain, not fast. */
#include "entropy/cm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t u32;
typedef uint16_t u16;
typedef int64_t i64;
#define G 0x2F0B4C47u

/* 6.2 */
static int sq_[5632], st_[4096];
static u32 rec[1024];
static int nstates, nx[256][2], ip[256], once[256];      /* once: only one of the two symbols was seen */
static int sq(int x) { return sq_[x + 2816]; }
static int st(u32 p) { return st_[p >> 4]; }
/* 6.8: input of a context whose node is in state s with probability P */
static int input(int s, u32 P)
{
    if (s == 0) return 0;
    if (!once[s]) return st(P);
    const int v = (5 * st(P)) >> 2;
    return v < -2816 ? -2816 : v > 2815 ? 2815 : v;
}
/* 6.7 */
static u32 class(u32 c)
{
    if (c == 10) return 0;
    if (c <= 32) return 1;
    if (c >= 128) return 5;
    if (c >= '0' && c <= '9') return 2;
    if (c >= 'a' && c <= 'z') return 3;
    if (c >= 'A' && c <= 'Z') return 4;
    return c == '"' || c == '\'' || c == '_' ? 6 : 7;
}
static int least(int a, int b) { return a < b ? a : b; }
static void tables(void)
{
    uint64_t e = 1u << 30;
    sq_[2816] = 32768;
    for (int i = 0; i <= 2816; i++) {
        const int p = (int)((e * 65536 + ((1u << 30) + e) / 2) / ((1u << 30) + e));
        if (i >= 1) sq_[2816 - i] = p;
        if (i >= 1 && i <= 2815) sq_[2816 + i] = 65536 - p;
        e = (e * 4278222862u + (1u << 31)) >> 32;
    }
    for (int p = 0; p < 4096; p++) { int x = -2816; while (sq(x) < 16 * p + 8) x++; st_[p] = x; }
    for (u32 n = 0; n < 1024; n++) rec[n] = (1u << 17) / (2 * n + 3);
    static int tri[300][3];
    static const int bound[6] = {40, 24, 9, 6, 5, 5};
    nstates = 1;
    for (int i = 0; i < nstates; i++) {
        for (int y = 0; y < 2; y++) {
            int s[3], c = tri[i][y] + 1, o = tri[i][1 - y], j;
            if (o > 2) o = 2 + (o > 3) + (o > 7) + (o > 12) + (o > 15) + (o > 31);
            const int h = bound[least(least(c, o), 5)];
            s[y] = c = least(c, h); s[1 - y] = o = least(o, h); s[2] = c && o ? y : 0;
            for (j = 0; j < nstates && memcmp(tri[j], s, sizeof s); j++) {}
            if (j == nstates) memcpy(tri[nstates++], s, sizeof s);
            nx[i][y] = j;
        }
        once[i] = !tri[i][0] != !tri[i][1];
        ip[i] = (6 * tri[i][1] + 1) * 65536 / (6 * (tri[i][0] + tri[i][1]) + 2);
    }
}

/* 6.3 .. 6.9 */
static const int nctx[4] = {4, 8, 12, 20};
static const int list[4][20] = {{0, 2, 6, 11}, {0, 1, 3, 6, 8, 9, 10, 12}, {0, 1, 3, 4, 6, 7, 8, 9, 10, 12, 13, 17},
                                {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 13, 14, 15, 16, 17, 18, 19, 20}};
static struct {
    int S, M, H, K, N;
    uint8_t *slots;
    u32 *TS, *TL;
    u32 A, hs, hl, c4, c8, first, col, word, word1, punct, skel, fp, num, cmp, quoted, str, key, lstart, lprev, mp, ml, ms, cool, rl, T;
    u16 SM[20][256], A2[65536][45], O1[65536], F0[256], F1[8192], FX[6][1 << 18];
    int W[4][4096][24], V[256][4], FW[32][32][8];
    u32 MB[4096], FD[65536], TF[1 << 14];
    struct { u32 byte, len, check; } RT[65536];
    u32 RP[3][16][8];
    int bad;
    /* block */
    u32 x1, x2, x, over, L;
    const uint8_t *in, *end, *base;      /* base: buffer such that position P is base[P - bias] */
    u32 bias;
} D;
static int at(u32 P) { return D.base[(u32)(P - D.bias)]; }
static int visible(u32 P) { const u32 d = D.A - P; return d >= 1 && d <= D.A - D.L; }

static u32 code_byte(void) { if (D.in < D.end) return *D.in++; D.over++; return 0; }
static int decode(u32 p)
{
    const u32 mid = D.x1 + (u32)(((uint64_t)(D.x2 - D.x1) * p) >> 16);
    const int y = D.x <= mid;
    if (y) D.x2 = mid; else D.x1 = mid + 1;
    while (D.x1 >> 24 == D.x2 >> 24) { D.x1 <<= 8; D.x2 = D.x2 << 8 | 255; D.x = D.x << 8 | code_byte(); }
    return y;
}
static void shift(u16 *s, int y, int r) { *s = (u16)(*s + (((y ? 65535 : 0) - *s) >> r)); }
static void count(u32 *v, int y)
{
    i64 P = *v >> 10; u32 n = *v & 1023;
    P += ((((i64)y << 22) - P) * rec[n]) >> 16;
    *v = (u32)P << 10 | (n + 1 < 1023 ? n + 1 : 1023);
}
static int dot(const int *x, const int *w, int n)
{
    i64 s = 0;
    for (int i = 0; i < n; i++) s += x[i] * w[i];
    s >>= 14;
    return s < -2816 ? -2816 : s > 2815 ? 2815 : (int)s;
}
static void train(const int *x, int *w, int n, int e)
{
    for (int i = 0; i < n; i++) {
        const int v = w[i] + ((x[i] * e + (1 << 14)) >> 15);
        w[i] = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
    }
}
static void create(int cfg)
{
    free(D.slots); free(D.TS); free(D.TL);
    memset(&D, 0, sizeof D);
    D.S = cfg & 15; D.M = cfg >> 4; D.H = 16 + D.S; D.K = D.H <= 24 ? D.H - 2 : 22; D.N = nctx[D.M];
    D.slots = calloc((size_t)1 << D.H, 1);
    D.TS = calloc((size_t)1 << D.K, 4); D.TL = calloc((size_t)1 << D.K, 4);
    if (!D.slots || !D.TS || !D.TL) exit(2);
    D.A = 1;
    static const int tail[4] = {6000, 1400, 3700, 2000};
    for (int j = 0; j < 20; j++) for (int s = 0; s < nstates; s++) D.SM[j][s] = (u16)ip[s];
    for (int k = 0; k < 4; k++) for (int r = 0; r < 4096; r++) for (int i = 0; i < D.N + 4; i++) D.W[k][r][i] = i < D.N ? 3700 : tail[i - D.N];
    for (int r = 0; r < 256; r++) for (int i = 0; i < 4; i++) D.V[r][i] = 4096;
    for (int r = 0; r < 65536; r++) {
        for (int j = 0; j < 45; j++) D.A2[r][j] = (u16)sq(j < 44 ? 128 * (j - 22) : 2815);
        D.O1[r] = 0x8000; D.FD[r] = 0xff000000u;
    }
    for (int i = 0; i < 4096; i++) D.MB[i] = 0x80000000u;
    for (int i = 0; i < 384; i++) D.RP[i / 128][i / 8 % 16][i % 8] = 0xc0000000u;
    for (int i = 0; i < 256; i++) D.F0[i] = 0xc000;
    for (int i = 0; i < 8192; i++) D.F1[i] = 0xf000;
    for (int k = 0; k < 6; k++) for (int i = 0; i < 1 << 18; i++) D.FX[k][i] = 0xd000;
    for (int f = 0; f < 32; f++) for (int r = 0; r < 32; r++) for (int i = 0; i < 8; i++) D.FW[f][r][i] = i ? 2340 : 8192;
}
static int wordbyte(u32 c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 128; }
static int digit(u32 c) { return c >= '0' && c <= '9'; }
/* Before D.A moves on: the byte at D.A was c. */
static void fields(u32 c)
{
    if (c == '"') { D.quoted ^= 1; if (D.quoted) D.str = 0; }
    else if (D.quoted) D.str = (D.str + c + 1) * G;
    else if (c == ':') D.key = D.str;
    if (digit(c) || (D.num && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))) {
        if (D.fp) { const u32 o = (u32)at(D.fp); if (!D.cmp) D.cmp = c > o ? 1 : c < o ? 2 : 0; D.fp++; }
        if (!D.num) D.skel = (D.skel + '0' + 1) * G;
        D.num++;
        return;
    }
    D.num = D.cmp = 0;
    D.skel = (D.skel + c + 1) * G;
    if (c == 10) D.skel = D.quoted = D.str = D.key = 0;
    if (wordbyte(c)) { if (D.fp) D.fp = (u32)at(D.fp) == c ? D.fp + 1 : 0; return; }
    u32 *e = &D.TF[D.skel * 0x9E3779B1u >> 18];
    D.A++;
    D.fp = *e && visible(*e) ? *e : 0;
    *e = D.A;
    D.A--;
}
static u32 field_byte(void) { return D.fp ? (u32)at(D.fp) : 256; }
static u32 field_state(void) { return D.num ? D.cmp ? 2 : 1 : digit(field_byte()) ? 3 : 0; }
static void history(u32 c)
{
    D.hs = D.hs * (G << 6) + c + 1; D.hl = D.hl * (G << 2) + c + 1;
    D.c8 = D.c8 << 8 | D.c4 >> 24; D.c4 = D.c4 << 8 | c;
    if (D.col < 4) D.first = D.first << 8 | c;
    D.col++;
    if (wordbyte(c))
        D.word = (D.word + c + 1) * G;
    else {
        if (D.word) { D.word1 = D.word; D.word = 0; }
        D.punct = (D.punct + c + 1) * 0x3D4D51CBu;
        if (c == 10) { D.lprev = D.lstart; D.lstart = D.A + 1; D.col = D.punct = D.first = 0; }
    }
    fields(c);
}
static u32 mix(u32 h) { h ^= h >> 15; h *= 0x9E3779B1u; return h ^ h >> 13; }
static uint8_t *find(u32 h)
{
    uint8_t *line = D.slots + (size_t)((h >> 10) % (1u << (D.H - 6))) * 64, *s, *low = NULL;
    const u32 f = h >> 8 & 3;
    for (u32 i = 0; i < 4; i++) {
        s = line + 16 * (f ^ i);
        if (s[0] == (h & 255)) return s;
        if (!low || s[1] < low[1]) low = s;
    }
    memset(low, 0, 16); low[0] = (uint8_t)h;
    return low;
}
static int mixed(int q, u32 R, u32 Q)
{
    const int N = D.N;
    const u32 c4 = D.c4, c8 = D.c8, c1 = c4 & 255, U = D.lprev + D.col, col = D.col < 255 ? D.col : 255;
    const int rate = 7 + (D.T >> 12 < 8 ? 8 - (int)(D.T >> 12) : 0);
    if (D.T < 1u << 30) D.T++;
    u32 ab = 0, ab1 = 0, h[20];
    if (D.lprev && D.lstart - D.lprev > D.col && visible(U)) ab = (u32)at(U);
    if (ab && visible(U + 1)) ab1 = (u32)at(U + 1);
    const u32 o0 = field_byte(), o1 = D.fp && visible(D.fp + 1) ? (u32)at(D.fp + 1) : 0, FS = field_state();
    const u32 dv = o0 << 8 | o1, du = 0x80000000u | D.cmp << 8 | (D.num > 0), qq = q < 0 ? 256 : (u32)q, ds = c1 >= '0' && c1 <= '9' ? c1 : 0;
    const u32 vu[21][2] = {
        {c4 & 0xffff, 0}, {c4 & 0xffffff, 0}, {D.word, c1}, {FS ? dv : D.key, FS ? du : D.word * 3 + c1}, {ab << 16 | col, 0},
        {ab << 8 | c1, ab1}, {c4, 0}, {c4, c8 & 0xffff}, {D.word * 3 + D.word1, c1}, {D.punct, c1 | ab << 8},
        {qq << 8 | c1, D.ms}, {FS ? dv : D.punct, FS ? du : c1 | ab << 8}, {D.first, D.word * 3 + c1}, {D.num, ds}, {0, 0},
        {c4 & 0xff00ff00u, 0}, {ab << 24 | (c4 & 0xffff), ab1}, {D.punct, D.word}, {dv, du}, {D.key, D.str}, {o0 << 16 | qq, D.cmp}};
    for (int j = 0; j < N; j++) {
        const u32 i = (u32)list[D.M][j];
        h[j] = mix(vu[i][0] * 0x2C1B3C6Du + (vu[i][1] + i * 0x01000193u) * 0x297A2D39u);
    }
    const u32 t = mix(D.word * 0x2C1B3C6Du + (c4 & 0xffff) * 0x297A2D39u), e = t >> 16, len = D.RT[e].check == (t & 15) ? D.RT[e].len : 0;
    const u32 rb = D.RT[e].byte, agree = q < 0 ? 0 : rb == (u32)q ? 1 : 2;
    const u32 k1 = class(c1), k2 = class(c4 >> 8 & 255), k3 = class(c4 >> 16 & 255);
    const u32 E0 = 8 * D.quoted + k1, E2 = (k3 >= 2 && k3 <= 5 ? 256 : 0) + 32 * k1 + 4 * k2 + (D.ml >= 32 ? 3 : D.ml >= 12 ? 2 : D.ml >= 1 ? 1 : 0);
    uint8_t *slot[20];
    int s[2][20], P[2][20];              /* by value of the bit above */
    u32 c0 = 1, seen = 0;
    int y = 0;
    for (int b = 0; b < 8; b++) {
        const u32 node = b < 4 ? c0 : (1u << (b - 4)) | (c0 & ((1u << (b - 4)) - 1));
        if (b == 0 || b == 4) {
            seen = 0; y = 0;
            for (int j = 0; j < N; j++) {
                if (b == 4) {
                    const u32 m = mix(h[j] + c0 * 0x9E3779B1u);
                    h[j] = list[D.M][j] < 4 || D.M == 3 ? m : ((h[j] ^ 1024) & ~1023u) | (m & 1023);
                }
                slot[j] = find(h[j]);
                seen += slot[j][1] != 0;
            }
            for (int j = 0; j < N; j++) { s[0][j] = slot[j][1]; P[0][j] = D.SM[j][s[0][j]]; }
        }
        int sj[20], Pj[20], x[24] = {0}, o[4];
        memcpy(sj, s[y], sizeof sj); memcpy(Pj, P[y], sizeof Pj);
        const int expected = q >= 0 && (u32)(q | 256) >> (8 - b) == c0, eb = expected ? q >> (7 - b) & 1 : 0;
        u32 *Z = &D.MB[8 * R + (u32)b];
        for (int j = 0; j < N; j++) x[j] = input(sj[j], (u32)Pj[j]);
        if (expected) { const int a = st(*Z >> 16); x[N] = eb ? a : -a; }
        u32 *Y = len && (rb | 256) >> (8 - b) == c0 ? &D.RP[agree][len][b] : NULL;
        const int nb = (int)(rb >> (7 - b) & 1);
        if (Y) { const int a = st(*Y >> 16); x[N + 1] = nb ? a : -a; }
        x[N + 2] = st(D.O1[c1 << 8 | c0]);
        x[N + 3] = 256;
        int *row[4] = {D.W[0][256 * E0 + c0], D.W[1][8 * (expected ? Q : 0) + (u32)b], D.W[2][8 * E2 + (u32)b], D.W[3][8 * (21 * FS + seen) + (u32)b]};
        for (int k = 0; k < 4; k++) o[k] = dot(x, row[k], N + 4);
        const int g = dot(o, D.V[c0], 4), pf = sq(g), i = (g + 2816) >> 7, f = (g + 2816) & 127;
        u16 *r2 = D.A2[(expected ? (u32)(q + 1) & 255 : 0) << 8 | c0];
        const int p2 = (r2[i] * (128 - f) + r2[i + 1] * f) >> 7;
        if (b != 3 && b != 7)
            for (int v = 0; v < 2; v++)
                for (int j = 0; j < N; j++) { s[v][j] = slot[j][2 * node + (u32)v]; P[v][j] = D.SM[j][s[v][j]]; }
        y = decode((u32)(pf + 3 * p2 + 2) >> 2);
        if (abs((y << 16) - pf) > 1024) {
            for (int k = 0; k < 4; k++) train(x, row[k], N + 4, (((y << 16) - sq(o[k])) * rate) >> 5);
            train(o, D.V[c0], 4, (((y << 16) - pf) * 2) >> 5);
        }
        shift(&r2[i + (f >> 6)], y, 6);
        for (int j = 0; j < N; j++) {
            D.SM[j][sj[j]] = (u16)(Pj[j] + (((y ? 65535 : 0) - Pj[j]) >> 7));
            slot[j][node] = (uint8_t)nx[sj[j]][y];
        }
        shift(&D.O1[c1 << 8 | c0], y, 6);
        if (expected) count(Z, y == eb);
        if (Y) count(Y, y == nb);
        c0 = c0 << 1 | (u32)y;
    }
    c0 &= 255;
    D.RT[e].len = len && rb == c0 ? (u32)least((int)len + 1, 15) : 1;
    D.RT[e].byte = c0; D.RT[e].check = t & 15;
    return (int)c0;
}
static u32 bucket(u32 n)
{
    if (n < 16) return n;
    if (n < 32) return 16 + ((n - 16) >> 2);
    u32 l = 5;
    while (n >> (l + 1)) l++;
    const u32 b = 10 + 2 * l + (n >> (l - 1) & 1);
    return b < 31 ? b : 31;
}
static void try(u32 P, u32 min)
{
    if (!P || P == D.mp || !visible(P)) return;
    u32 n = 0;
    while (n < 64 && visible(P - n - 1) && at(D.A - n - 1) == at(P - n - 1)) n++;
    if (n >= min && n > D.ml) { D.mp = P; D.ml = n; D.ms = 0; }
}
static int alike(u32 P, u32 most) { u32 n = 0; while (n < most && visible(P - n - 1) && at(D.A - n - 1) == at(P - n - 1)) n++; return (int)n; }
static void realign(void)
{
    if (D.mp - D.L < 36 || D.A - D.mp <= 32) return;
    for (u32 d = 1; d <= 32; d++)
        for (int side = 0; side < 2; side++) {
            const u32 P = side ? D.mp - d : D.mp + d;
            if (alike(P, 4) < 4) continue;
            D.mp = P; D.ml = (u32)alike(P, 32); D.ms = 2;
            return;
        }
}
/* buf[lo..start) is the available history. Returns 1 if the payload is valid. */
static int spec_decode(int *live, const uint8_t *src, size_t len, uint8_t *buf, u32 lo, u32 start, u32 end)
{
    if (len < 2 || src[0] >> 6 || (src[0] & 15) > 11) return 0;
    if (!*live) { create(src[0]); D.bias = 1 - start; *live = 1; }
    if (src[0] != (D.S | D.M << 4)) return 0;
    const u32 thr = src[1];
    D.x1 = 0; D.x2 = 0xffffffffu; D.over = 0; D.bad = 0; D.in = src + 2; D.end = src + len;
    D.base = buf; D.L = lo + D.bias; D.A = start + D.bias;
    for (int i = 0; i < 4; i++) D.x = D.x << 8 | code_byte();
    if (D.mp && !visible(D.mp)) D.mp = D.ml = 0;
    if (D.fp && !visible(D.fp)) D.fp = 0;
    for (u32 pos = start; pos < end; pos++, D.A++) {
        const int deep = D.ml >= 512;
        u32 *ts = &D.TS[D.hs >> (32 - D.K)], *tl = &D.TL[D.hl >> (32 - D.K)];
        if (D.ml < 16) try(*tl, 14);
        if (D.ml < 16) try(*ts, 6);
        *ts = *tl = D.A;
        if (D.rl) { D.rl--; if (D.ml < 4 && D.mp) realign(); }
        int c, q = -1, x[8] = {0}, p = 0, said_no = 0;
        u16 *F[8] = {0};
        const u32 B = bucket(D.ml), o = field_byte();
        if (!D.mp) c = mixed(-1, 0, 0);
        else {
            q = at(D.mp);
            int *FW = D.FW[(wordbyte((u32)q) ? 16 : 0) + (wordbyte(D.c4 & 255) ? 8 : 0) + (o != 256 && o != (u32)q ? 4 : 0) + field_state()][B];
            const u32 R = 256 | D.ms << 5 | B;
            if (deep) {
                u32 *f = &D.FD[(u32)q << 8 | (D.c4 & 255)], pd = *f >> 16;
                if (pd < 65535) pd++;
                const int hit = decode(pd);
                count(f, hit);
                said_no = !hit; c = hit ? q : mixed(q, R, 1);
            } else {
                const u32 v[6] = {D.c4 << 16, D.word, D.c4, D.punct, D.c4 << 8, o | (D.col < 255 ? D.col : 255) << 9 | D.cmp << 20};
                F[0] = &D.F0[D.ms << 5 | B]; F[1] = &D.F1[B << 8 | (u32)q];
                for (int i = 0; i < 6; i++) F[2 + i] = &D.FX[i][(v[i] * 0x2C1B3C6Du + (u32)q * 0x297A2D39u) >> 14];
                for (int i = 0; i < 8; i++) x[i] = st(*F[i]);
                const int sf = dot(x, FW, 8);
                p = sq(sf);
                if ((u32)p >= 256 * thr) { said_no = !decode((u32)p); c = said_no ? mixed(q, R, 1) : q; }
                else c = mixed(q, (u32)(sf + 2816) >> 5, 2 + ((u32)(sf + 2816) >> 7));
            }
            const int hit = c == q;
            if (said_no && hit) D.bad = 1;
            if (!deep) {
                for (int i = 0; i < 8; i++) shift(F[i], hit, i < 2 ? 6 : 4);
                train(x, FW, 8, (((hit << 16) - p) * 6) >> 5);
            }
            D.mp++;
            if (hit) {
                if (D.ml < 65535) D.ml++;
                if (D.cool) D.cool--; else if (D.ms) { D.ms--; D.cool = 16; }
            } else { if (D.ml >= 6) D.rl = 24; D.ml = 0; D.cool = 16; if (D.ms < 7) D.ms++; }
            if (!D.mp) D.ml = 0;
        }
        buf[pos] = (uint8_t)c;
        history((u32)c);
    }
    for (u32 k = 0;; k++) {
        const uint64_t unit = (uint64_t)1 << (32 - 8 * k), t = (D.x1 + unit - 1) / unit * unit;
        if (t <= D.x2) return !D.bad && D.in == D.end && D.over == 4 - k && D.x == (u32)t;
    }
}

/* ---- comparison ---- */
static const aer_allocator heap;
static u32 seed = 777;
static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static int cases, bad, accepted;
#define CHECK(c) do { cases++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

/* Codes in[0..n) in random blocks with a window, leaving some blocks to other types; spoils one payload if asked. */
static void compare(const uint8_t *in, u32 n, unsigned cfg, u32 window, u32 maxblock, int gaps, int spoil)
{
    uint8_t *a = malloc(n + 1), *b = malloc(n + 1), *z = malloc(maxblock + maxblock / 8 + 64);
    aer_cm *e = aer_cm_new(&heap, cfg), *d = aer_cm_new(&heap, cfg);
    int live = 0;
    if (!a || !b || !z || !e || !d) exit(2);
    for (u32 pos = 0, end; pos < n; pos = end) {
        end = n - pos < maxblock ? n : pos + 1 + rnd() % maxblock;
        if (gaps && rnd() % 4 == 0) { memcpy(a + pos, in + pos, end - pos); memcpy(b + pos, in + pos, end - pos); continue; }
        const u32 lo = pos > window ? pos - window : 0;
        aer_cm_threshold(e, rnd() % 3 ? 242 : rnd() & 255);
        size_t k = aer_cm_encode(e, in, lo, pos, end, z, maxblock + maxblock / 8 + 64);
        CHECK(k);
        const int hurt = spoil && rnd() % 3 == 0;
        if (hurt) {
            if (rnd() & 1) z[rnd() % k] ^= (uint8_t)(1u << (rnd() & 7));
            else if (rnd() & 1) k -= 1 + rnd() % (u32)least((int)k - 1, 5);
            else z[k++] = (uint8_t)rnd();
            if (k >= 2 && z[0] != cfg) z[0] = (uint8_t)cfg;     /* cfg handling is the frame layer's */
        }
        const int ok = aer_cm_decode(d, z, k, a, lo, pos, end) == AER_OK;
        CHECK(spec_decode(&live, z, k, b, lo, pos, end) == ok);
        if (k >= 2) CHECK(!memcmp(a + pos, b + pos, end - pos));
        if (hurt) { bad++; accepted += ok; break; }
        CHECK(ok && !memcmp(in + pos, b + pos, end - pos));
    }
    aer_cm_free(e); aer_cm_free(d); free(a); free(b); free(z);
}
#ifdef SPEC_VECTORS
#define XXH_INLINE_ALL
#include "xxhash.h"
static void vectors(void)
{
    static uint8_t in[100000], z[120000], t[8192];
    size_t k = 0;
    for (int x = -2816; x < 2816; x++) { t[k++] = (uint8_t)sq(x); t[k++] = (uint8_t)(sq(x) >> 8); if (k == sizeof t) break; }
    int sum = 0, sums = 0;
    for (int i = 0; i < 5632; i++) sum += sq_[i];
    for (int i = 0; i < 4096; i++) sums += abs(st_[i]);
    printf("states %d sum sq %d sum |st| %d\n", nstates, sum, sums);
    uint8_t *nb = t; k = 0;
    for (int i = 0; i < nstates; i++) { nb[k++] = (uint8_t)nx[i][0]; nb[k++] = (uint8_t)nx[i][1]; }
    printf("nx %016llx\n", (unsigned long long)XXH64(t, k, 0));
    static const char *text = "for (i = 0; i < 9; i++) a[i] = 0;\nfor (i = 0; i < 9; i++) b[i] = 1;\n";
    aer_cm *e = aer_cm_new(&heap, 0x10);
    k = aer_cm_encode(e, (const uint8_t *)text, 0, 0, (u32)strlen(text), z, sizeof z);
    printf("text %zu ->", strlen(text));
    for (size_t i = 0; i < k; i++) printf(" %02x", z[i]);
    printf("\n"); aer_cm_free(e);
    u32 v = 1;                           /* repeated text with edits */
    for (int i = 0; i < 100000; i++) {
        v = v * 1103515245u + 12345u;
        const u32 r = v >> 16;
        in[i] = (uint8_t)(i < 1000 || r % 200 == 0 ? (r % 11 == 0 ? 10 : 32 + r % 64) : in[i - 1000 + (i / 5000) % 3 * 7]);
    }
    printf("content %016llx\n", (unsigned long long)XXH64(in, sizeof in, 0));
    for (unsigned m = 0; m < 4; m++) {
        e = aer_cm_new(&heap, m << 4 | 2);
        k = aer_cm_encode(e, in, 0, 0, sizeof in, z, sizeof z);
        printf("cfg %02x len %zu xxh %016llx\n", m << 4 | 2, k, (unsigned long long)XXH64(z, k, 0));
        aer_cm_free(e);
    }
    for (unsigned c = 0; c < 12; c++) printf("S %u mem %.2f MiB\n", c, (double)aer_cm_memory(c) / 1048576);
}
#endif
int main(int argc, char **argv)
{
    tables();
#ifdef SPEC_VECTORS
    vectors();
#endif
    for (int a = 1; a < argc; a++) {     /* whole files, for longer runs by hand */
        FILE *f = fopen(argv[a], "rb");
        if (!f) return 2;
        static uint8_t in[1 << 24];
        const u32 n = (u32)fread(in, 1, sizeof in, f);
        fclose(f);
        for (unsigned m = 0; m < 4; m++) compare(in, n, m << 4 | (4 + m), 1u << 20, 1u << 21, 0, 0);
        printf("%s: %u bytes, 4 models ok\n", argv[a], n);
    }
    enum { N = 24000 };
    static uint8_t in[N];
    static const char *const w[8] = {"return ", "static int ", "x = 0;\n", "    if (", "2026-12-22 INFO ", "\"key\": ", "}\n", "\t\tok\xc3\xa9\n"};
    for (int round = 0; round < (argv[1] ? 12 : 200); round++) {
        u32 n = 1 + rnd() % N, i = 0;
        u32 back = 1 + rnd() % 3000;
        const u32 edit = 20 + rnd() % 2000;
        while (i < n) {
            if (round % 6 == 5) in[i++] = (uint8_t)rnd();
            else if (i >= 4000 && i >= back && round % 3) {
                if (rnd() % edit == 0) back = round % 4 ? 1 + (back + rnd() % 80) % 3500 : back;     /* insertions and deletions near and far */
                in[i] = rnd() % edit ? in[i - back] : (uint8_t)rnd(); i++;
            }
            else for (const char *s = w[rnd() & 7]; *s && i < n; ) in[i++] = (uint8_t)*s++;
        }
        compare(in, n, (unsigned)(round & 3) << 4 | rnd() % 3, round % 5 ? 1u << (10 + rnd() % 5) : 1u << 30,
                round & 4 ? N : 1500, round % 7 == 0, round % 2);
    }
    for (int round = 0; round < 40; round++) {   /* number columns under a small window and tiny blocks */
        u32 n = 0;
        for (u32 line = 0; n + 60 < N; line++)
            n += (u32)snprintf((char *)in + n, 60, "{\"id\": \"%u\", t=%08x.%u}\n", 1000 + line * 7, rnd() >> 20 * (rnd() & 1), rnd() % 1000);
        compare(in, n, (unsigned)(round & 3) << 4, 30 + rnd() % 200, 1 + rnd() % 40, 0, 0);
    }
    printf("ok %d checks, %d spoiled payloads, %d of them valid\n", cases, bad, accepted);
    return 0;
}
