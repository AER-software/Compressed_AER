/* proofs/03-parsing.md (repricing) and 04-partition.md: exact FORMAT.md block sizes on small inputs.
   LZ here uses explicit offsets only, so that the parse DP is exact for its prices. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAXN = 96, SYM = 256, INF = 1 << 24 };
#define CHECK(e) do { if (!(e)) { printf("FAIL line %d: %s\n", __LINE__, #e); exit(1); } } while (0)

static uint8_t x[MAXN];
static uint32_t seed = 7;
static int rnd(int k) { seed = seed * 1664525u + 1013904223u; return (int)((seed >> 16) % (unsigned)k); }
static int vlen(int v) { int n = 1; while (v >= 128) { v >>= 7; n++; } return n; }
static int bucket(int v, int *extra) {
    int n = 0;
    *extra = 0;
    if (v < 16) return v;
    while (v >> (n + 1)) n++;
    *extra = n - 2;
    return 16 + 4 * (n - 4) + (v >> (n - 2) & 3);
}

/* ---- one symbol stream ---- */
typedef struct { int freq[SYM], count; } stream;
/* Huffman lengths; a single used symbol gets length 0 (mode 1). Returns the body in bits. */
static int huffman(const stream *s, int *len) {
    int w[SYM], comp[SYM], live = 0, bits = 0;
    for (int i = 0; i < SYM; i++) { w[i] = s->freq[i]; comp[i] = i; len[i] = 0; live += w[i] > 0; }
    for (; live > 1; live--) {
        int a = -1, b = -1;
        for (int i = 0; i < SYM; i++) {
            if (!w[i]) continue;
            if (a < 0 || w[i] < w[a]) { b = a; a = i; } else if (b < 0 || w[i] < w[b]) b = i;
        }
        for (int i = 0; i < SYM; i++) if (s->freq[i] && (comp[i] == a || comp[i] == b)) { len[i]++; comp[i] = a; }
        w[a] += w[b];
        w[b] = 0;
    }
    for (int i = 0; i < SYM; i++) { bits += s->freq[i] * len[i]; CHECK(len[i] <= 12); }
    return bits;
}
static int table_bytes(const int *len) {
    int max = SYM - 1, nib = 0;
    while (!len[max]) max--;
    for (int i = 0; i <= max;) {
        int r = 1;
        while (i + r <= max && len[i + r] == len[i]) r++;
        if (!len[i] && r >= 19) { nib += 3; i += r < 274 ? r : 274; }
        else if (!len[i] && r >= 3) { nib += 2; i += r < 18 ? r : 18; }
        else if (i && len[i] == len[i - 1] && r >= 3) { nib += 2; i += r < 18 ? r : 18; }
        else { nib++; i++; }
    }
    return 1 + (nib + 1) / 2;
}
static int stream_bytes(const stream *s, int *body) {
    int len[SYM], used = 0;
    if (!s->count) return 0;
    int bits = huffman(s, len);
    *body += bits;
    for (int i = 0; i < SYM; i++) used += s->freq[i] > 0;
    if (used == 1) return 2;
    int nb = (bits + 7) / 8, coded = 1 + table_bytes(len) + vlen(nb) + nb;
    return coded < 1 + s->count ? coded : 1 + s->count;
}

/* ---- parse of x[from..to) with history from 0 ---- */
typedef struct { stream s[4]; int nseq, extra; } parse;   /* LIT LL ML OF */
typedef struct { int p[4][SYM]; } prices;
static void add(stream *s, int v) { s->freq[v]++; s->count++; }
static void add_seq(parse *P, int ll, int m, int d) {
    int e;
    add(&P->s[1], bucket(ll, &e)); P->extra += e;
    add(&P->s[2], bucket(m - 3, &e)); P->extra += e;
    add(&P->s[3], bucket(d + 2, &e)); P->extra += e;
    P->nseq++;
}
static int match(int p, int d, int to) { int m = 0; while (p + m < to && x[p + m] == x[p + m - d]) m++; return m; }

static int payload(const parse *P, int *body) {
    int b = P->extra, size = vlen(P->nseq) + vlen(P->s[0].count) + (P->extra + 7) / 8;
    for (int k = 0; k < 4; k++) size += stream_bytes(&P->s[k], &b);
    if (body) *body = b;
    return size;
}
static void parse_greedy(int from, int to, parse *P) {
    memset(P, 0, sizeof *P);
    int run = 0;
    for (int p = from; p < to;) {
        int bm = 0, bd = 0;
        for (int d = 1; d <= p; d++) { int m = match(p, d, to); if (m > bm) { bm = m; bd = d; } }
        if (bm < 3) { add(&P->s[0], x[p++]); run++; continue; }
        add_seq(P, run, bm, bd);
        run = 0;
        p += bm;
    }
}
static void parse_dp(int from, int to, const prices *c, parse *P) {
    static int D[MAXN + 1], bp[MAXN + 1], bm[MAXN + 1], bd[MAXN + 1];
    for (int i = to; i >= from; i--) {
        int lit = 0;
        D[i] = 0;
        bm[i] = 0;
        for (int k = i; k < to; k++) D[i] += c->p[0][x[k]];
        for (int p = i; p < to; lit += c->p[0][x[p++]])
            for (int d = 1; d <= p; d++) {
                int mm = match(p, d, to), a, b, e;
                if (mm < 3) continue;
                int base = lit + c->p[1][bucket(p - i, &a)] + c->p[3][bucket(d + 2, &b)] + a + b;
                for (int m = 3; m <= mm; m++) {
                    int t = base + c->p[2][bucket(m - 3, &e)] + D[p + m];
                    if (t + e < D[i]) { D[i] = t + e; bp[i] = p; bm[i] = m; bd[i] = d; }
                }
            }
    }
    memset(P, 0, sizeof *P);
    for (int i = from; i < to; i = bp[i] + bm[i]) {
        int stop = bm[i] ? bp[i] : to;
        for (int k = i; k < stop; k++) add(&P->s[0], x[k]);
        if (!bm[i]) break;
        add_seq(P, bp[i] - i, bm[i], bd[i]);
    }
}
static void price(const parse *P, int absent, prices *c) {
    for (int k = 0; k < 4; k++) {
        huffman(&P->s[k], c->p[k]);
        for (int i = 0; i < SYM; i++) if (!P->s[k].freq[i]) c->p[k][i] = absent;
    }
}

static void random_text(int n, int alpha) {
    for (int i = 0; i < n;) {
        if (i > 4 && rnd(3)) {
            int d = 1 + rnd(i), m = 3 + rnd(9);
            while (m-- && i < n) { x[i] = x[i - d]; i++; }
        } else x[i++] = (uint8_t)('a' + rnd(alpha));
    }
}
static void show(int n) { printf("\""); for (int i = 0; i < n; i++) putchar(x[i]); printf("\""); }

static void repricing(void) {
    int up_closed = 0, up_open = 0, cycles = 0, runs = 0;
    for (int it = 0; it < 1000; it++) {
        int n = 24 + rnd(40);
        random_text(n, 2 + rnd(6));
        for (int open = 0; open < 2; open++) {
            parse P;
            prices c;
            int size[12], body[12];
            parse_greedy(0, n, &P);
            size[0] = payload(&P, &body[0]);
            for (int t = 1; t < 12; t++) {
                price(&P, open ? 8 : INF, &c);
                parse_dp(0, n, &c, &P);
                size[t] = payload(&P, &body[t]);
                if (!open) CHECK(body[t] <= body[t - 1]);   /* theorem: closed alphabet, body bits only */
                if (size[t] > size[t - 1] && !(open ? up_open++ : up_closed++)) {
                    printf("repricing (%s) %d -> %d bytes, body %d -> %d bits, pass %d, x=",
                           open ? "absent symbols cost 8" : "absent symbols forbidden", size[t - 1], size[t],
                           body[t - 1], body[t], t);
                    show(n);
                    printf("\n");
                }
            }
            if (size[11] != size[10] && size[11] == size[9]) cycles++;
        }
        runs++;
    }
    CHECK(up_closed && up_open);
    printf("repricing: %d inputs, size rose %d times closed, %d times open, %d runs still alternating\n",
           runs, up_closed, up_open, cycles);
}

/* ---- partition ---- */
enum { K = 12, STEP = 8 };
static int block_cost(int i, int j) {
    int n = j - i, same = 1, best = 1 + vlen(n) + n;
    for (int k = i + 1; k < j; k++) same &= x[k] == x[i];
    if (same) return 1 + vlen(n) + 1;
    parse P;
    parse_greedy(i, j, &P);
    int c = payload(&P, NULL);
    if (c + vlen(c) <= n && 1 + vlen(n) + vlen(c) + c < best) best = 1 + vlen(n) + vlen(c) + c;
    return best;
}
static void partition(void) {
    int drops = 0, whole_bad = 0, finest_bad = 0, edges = 0, all = 0;
    for (int it = 0; it < 400; it++) {
        random_text(K * STEP, 2 + rnd(20));
        if (it % 4 == 0) memset(x + STEP * rnd(6), 'z', (size_t)(STEP * (1 + rnd(6))));
        int cost[K + 1][K + 1], C[K + 1] = {0}, Q[K + 1] = {0};
        for (int i = 0; i < K; i++) for (int j = i + 1; j <= K; j++) cost[i][j] = block_cost(i * STEP, j * STEP);
        for (int j = 1; j <= K; j++) {
            C[j] = INF;
            for (int i = 0; i < j; i++) if (C[i] + cost[i][j] < C[j]) C[j] = C[i] + cost[i][j];
        }
        /* Exact pruning: every block costs at least 3 bytes, so skip an edge that cannot improve. */
        for (int j = 1; j <= K; j++) {
            Q[j] = INF;
            for (int i = j - 1; i >= 0; i--) {
                all++;
                if (Q[i] + 3 >= Q[j]) continue;
                edges++;
                if (Q[i] + cost[i][j] < Q[j]) Q[j] = Q[i] + cost[i][j];
            }
            CHECK(Q[j] == C[j]);
        }
        int best = INF;
        for (unsigned cut = 0; cut < 1u << (K - 1); cut++) {
            int t = 0, i = 0;
            for (int j = 1; j <= K; j++) if (j == K || cut >> (j - 1) & 1) { t += cost[i][j]; i = j; }
            if (t < best) best = t;
        }
        CHECK(best == C[K]);
        int fine = 0;
        for (int j = 0; j < K; j++) fine += cost[j][j + 1];
        whole_bad += cost[0][K] > best;
        finest_bad += fine > best;
        for (int j = 1; j < K; j++)
            if (C[j + 1] < C[j] && !drops++) {
                printf("prefix cost falls: C[%d bytes]=%d, C[%d bytes]=%d, x=", j * STEP, C[j], (j + 1) * STEP, C[j + 1]);
                show((j + 1) * STEP);
                printf("\n");
            }
    }
    CHECK(drops && whole_bad && finest_bad);
    printf("partition: DP exact on 400 inputs x %d partitions, %d of %d edges evaluated, prefix cost fell %d times\n",
           1 << (K - 1), edges, all, drops);
}

/* Two blocks, modes RAW or S. S is an adaptive order-0 model whose counts persist across S blocks. */
static double s_cost(int *f, int *tot, const uint8_t *p, int n) {
    double b = 0;
    for (int i = 0; i < n; i++) { b += log2((double)*tot / f[p[i]]); f[p[i]] += 32; *tot += 32; }
    return b / 8 + 3;   /* comp_len and flush */
}
static double pair_cost(int modes, const uint8_t *blk, int n) {
    int f[256], tot = 256;
    double t = 0;
    for (int i = 0; i < 256; i++) f[i] = 1;
    for (int b = 0; b < 2; b++) t += 2.0 + (modes >> b & 1 ? s_cost(f, &tot, blk, n) : (double)n);
    return t;
}
static void shared_state(void) {
    const uint8_t blk[] = "abcabcabcabcabcabcabcabcabcabcab";
    int found = 0;
    for (int n = 3; n <= 32 && !found; n++) {
        /* Mode sets: bit b set = block b uses S. With n equal blocks, pair_cost(1) - raw - 2 is S from cold. */
        double raw = n + 2.0, cold = pair_cost(1, blk, n) - raw, best = pair_cost(0, blk, n);
        int arg = 0;
        for (int m = 1; m < 4; m++) if (pair_cost(m, blk, n) < best) { best = pair_cost(m, blk, n); arg = m; }
        /* Judged alone S loses to RAW, so a DP on independent costs picks RAW twice; S twice is smaller. */
        if (cold > raw + 0.05 && arg == 3 && best < 2 * raw - 0.05) {
            found = 1;
            printf("shared state: blocks of %d bytes, cold S %.2f > RAW %.0f, but S,S %.2f < RAW,RAW %.0f\n", n,
                   cold, raw, best, 2 * raw);
        }
    }
    CHECK(found);
}

int main(void) {
    repricing();
    partition();
    shared_state();
    return 0;
}
