/* proofs/03-parsing.md: fixed-cost parse DP against enumeration of every parse, and the two
   simplifications that fail: greedy-by-longest, and one state per position with recent distances. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { N = 12, MINM = 3, INF = 1 << 28 };
typedef struct { int lit[2], ll[N + 1], ml[N + 1], of[N + 3]; } costs;   /* of[v], v = offset value */
typedef struct { uint8_t r[3]; } reps;

static uint8_t x[N];
static int n;
static costs c;
static int use_reps;

#define CHECK(e) do { if (!(e)) { printf("FAIL line %d: %s\n", __LINE__, #e); exit(1); } } while (0)

static int legal(int p, int m, int d) {
    if (d < 1 || d > p || p + m > n) return 0;
    for (int i = 0; i < m; i++) if (x[p + i] != x[p + i - d]) return 0;
    return 1;
}
static int lits(int i, int j) {
    int s = 0;
    for (; i < j; i++) s += c.lit[x[i]];
    return s;
}
/* Offset value v -> distance and next state, exactly as FORMAT.md section 4. */
static int resolve(reps in, int v, reps *out) {
    int d = v >= 3 ? v - 2 : in.r[v], last = v >= 3 ? 2 : v;
    for (int k = last; k > 0; k--) in.r[k] = in.r[k - 1];
    in.r[0] = (uint8_t)d;
    *out = in;
    return d;
}

static int best_all;
static void enumerate(int i, reps r, int cost) {
    int t = cost + lits(i, n);
    if (t < best_all) best_all = t;
    for (int p = i; p + MINM <= n; p++)
        for (int v = use_reps ? 0 : 3; v <= p + 2; v++) {
            reps q;
            int d = resolve(r, v, &q);
            for (int m = MINM; p + m <= n && legal(p, m, d); m++)
                enumerate(p + m, q, cost + lits(i, p) + c.ll[p - i] + c.of[v] + c.ml[m]);
        }
}

/* D[i] = min(tail literals, min over (run, m, v) of cost + D[i+run+m]); distances cost by value only. */
static int dp_plain(void) {
    int D[N + 1];
    for (int i = n; i >= 0; i--) {
        D[i] = lits(i, n);
        for (int p = i; p + MINM <= n; p++)
            for (int d = 1; d <= p; d++)
                for (int m = MINM; p + m <= n && legal(p, m, d); m++) {
                    int t = lits(i, p) + c.ll[p - i] + c.of[d + 2] + c.ml[m] + D[p + m];
                    if (t < D[i]) D[i] = t;
                }
    }
    return D[0];
}

/* Exact: the state is (position, R0, R1, R2). */
static int memo[N + 1][N + 1][N + 1][N + 1];
static int dp_state(int i, reps r) {
    int *slot = &memo[i][r.r[0]][r.r[1]][r.r[2]];
    if (*slot) return *slot - 1;
    int b = lits(i, n);
    for (int p = i; p + MINM <= n; p++)
        for (int v = 0; v <= p + 2; v++) {
            reps q;
            int d = resolve(r, v, &q);
            for (int m = MINM; p + m <= n && legal(p, m, d); m++) {
                int t = lits(i, p) + c.ll[p - i] + c.of[v] + c.ml[m] + dp_state(p + m, q);
                if (t < b) b = t;
            }
        }
    *slot = b + 1;
    return b;
}

/* Invalid: keep only the cheapest arrival at each position, together with its recent distances. */
static int dp_one_state(void) {
    int D[N + 1], best = INF;
    reps R[N + 1];
    for (int i = 0; i <= n; i++) D[i] = INF;
    D[0] = 0;
    R[0] = (reps){{1, 4, 8}};
    for (int i = 0; i <= n; i++) {
        if (D[i] == INF) continue;
        if (D[i] + lits(i, n) < best) best = D[i] + lits(i, n);
        for (int p = i; p + MINM <= n; p++)
            for (int v = 0; v <= p + 2; v++) {
                reps q;
                int d = resolve(R[i], v, &q);
                for (int m = MINM; p + m <= n && legal(p, m, d); m++) {
                    int t = D[i] + lits(i, p) + c.ll[p - i] + c.of[v] + c.ml[m];
                    if (t < D[p + m]) { D[p + m] = t; R[p + m] = q; }
                }
            }
    }
    return best;
}

static int greedy(void) {
    int i = 0, cost = 0;
    for (int p = 0; p + MINM <= n;) {
        int bm = 0, bd = 0;
        for (int d = 1; d <= p; d++) {
            int m = 0;
            while (p + m < n && x[p + m] == x[p + m - d]) m++;
            if (m > bm) { bm = m; bd = d; }
        }
        if (bm < MINM) { p++; continue; }
        cost += lits(i, p) + c.ll[p - i] + c.of[bd + 2] + c.ml[bm];
        i = p += bm;
    }
    return cost + lits(i, n);
}

static uint32_t seed = 1;
static int rnd(int k) { seed = seed * 1664525u + 1013904223u; return (int)((seed >> 16) % (unsigned)k); }

static void show(const char *what, int got, int opt) {
    printf("%s: n=%d x=", what, n);
    for (int i = 0; i < n; i++) putchar('a' + x[i]);
    printf(" gives %d bits, optimum %d\n", got, opt);
}

int main(void) {
    const reps r0 = {{1, 4, 8}};
    long parses = 0;
    int greedy_bad = 0, state_bad = 0;
    for (int round = 0; round < 6; round++) {
        /* Round 0 has plain costs, so that its counterexamples can be checked by hand. */
        for (int i = 0; i < 2; i++) c.lit[i] = round ? 1 + rnd(9) : 6;
        for (int i = 0; i <= N; i++) { c.ll[i] = round ? rnd(8) : 2; c.ml[i] = round ? rnd(8) : 2; }
        for (int v = 0; v < N + 3; v++) c.of[v] = round ? rnd(12) : v < 3 ? 1 : 8;
        for (n = 0; n <= N; n++)
            for (unsigned bits = 0; bits < 1u << n; bits++) {
                for (int i = 0; i < n; i++) x[i] = bits >> i & 1;
                use_reps = 0;
                best_all = INF;
                enumerate(0, r0, 0);
                int plain = best_all;
                CHECK(dp_plain() == plain);
                int g = greedy();
                CHECK(g >= plain);
                if (g > plain && !greedy_bad++) show("greedy longest match", g, plain);
                use_reps = 1;
                best_all = INF;
                enumerate(0, r0, 0);
                memset(memo, 0, sizeof memo);
                CHECK(dp_state(0, r0) == best_all);
                int one = dp_one_state();
                CHECK(one >= best_all);
                if (one > best_all && !state_bad++) show("one state per position", one, best_all);
                parses++;
            }
    }
    CHECK(greedy_bad && state_bad);
    printf("parsing: %ld inputs, both DPs exact; greedy suboptimal on %d, one-state on %d\n", parses,
           greedy_bad, state_bad);
    return 0;
}
