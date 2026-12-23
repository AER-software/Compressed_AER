/* proofs/05-cm.md: carryless binary arithmetic coder with a 32-bit interval, its exact length identity,
   the per-decision loss bound, the one-byte flush, corrupt input, and the integer model primitives. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { printf("FAIL line %d: %s\n", __LINE__, #e); exit(1); } } while (0)

static uint64_t seed = 88172645463325252u;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)(seed >> 32); }

/* Interval [lo, hi], both ends included. p = P(bit = 1) in units of 2^-B, 0 <= p < 2^B. */
typedef struct { uint32_t lo, hi, x; const uint8_t *in; size_t n, shifts; } coder;
static uint32_t split(const coder *c, uint32_t p, int B) {
    return c->lo + (uint32_t)(((uint64_t)(c->hi - c->lo) * p) >> B);
}
static uint32_t width_minus_1(const coder *c) { return c->hi - c->lo; }

static double ideal, exact, worst_loss;
static uint32_t min_width;
static void encode(coder *c, uint8_t *out, int bit, uint32_t p, int B) {
    uint32_t mid = split(c, p, B);
    double N = (double)width_minus_1(c) + 1, N1 = (double)(mid - c->lo) + 1, Ns = bit ? N1 : N - N1;
    CHECK(c->hi > c->lo && mid >= c->lo && mid < c->hi);            /* both symbols keep a nonzero range */
    double P = ldexp(bit ? p : (1 << B) - (double)p, -B);
    if (N < min_width) min_width = (uint32_t)N;
    exact += log2(N / Ns);
    if (P > 0) {
        double loss = log2(P * N / Ns);
        CHECK(loss <= log2(N / (N - 1)) + 1e-9);
        if (loss > worst_loss) worst_loss = loss;
        ideal -= log2(P);
    }
    if (bit) c->hi = mid; else c->lo = mid + 1;
    while (!((c->lo ^ c->hi) >> 24)) {
        out[c->shifts++] = (uint8_t)(c->hi >> 24);
        c->lo <<= 8;
        c->hi = c->hi << 8 | 255;
    }
}
static size_t flush(coder *c, uint8_t *out) { out[c->shifts] = (uint8_t)(c->hi >> 24); return c->shifts + 1; }

static uint32_t next_byte(coder *c, size_t i) { return i < c->n ? c->in[i] : 0; }
static void dec_init(coder *c, const uint8_t *in, size_t n) {
    *c = (coder){0, UINT32_MAX, 0, in, n, 0};
    for (size_t i = 0; i < 4; i++) c->x = c->x << 8 | next_byte(c, i);
}
static int decode(coder *c, uint32_t p, int B) {
    uint32_t mid = split(c, p, B);
    int bit = c->x <= mid;
    if (bit) c->hi = mid; else c->lo = mid + 1;
    while (!((c->lo ^ c->hi) >> 24)) {
        c->lo <<= 8;
        c->hi = c->hi << 8 | 255;
        c->x = c->x << 8 | next_byte(c, 4 + c->shifts++);
    }
    CHECK(c->lo <= c->x && c->x <= c->hi);                           /* holds for corrupt input too */
    return bit;
}

enum { MAX = 1 << 16 };
static uint8_t bits[MAX], buf[4 * MAX + 8];
static uint32_t ps[MAX];
static size_t roundtrip(int n, int B) {
    coder c = {0, UINT32_MAX, 0, NULL, 0, 0};
    ideal = exact = 0;
    for (int i = 0; i < n; i++) encode(&c, buf, bits[i], ps[i], B);
    /* Length identity: 8 * shifts = sum log2(N/Ns) - 32 + log2(final width). */
    double fin = log2((double)width_minus_1(&c) + 1);
    CHECK(fabs(8.0 * (double)c.shifts - (exact - 32 + fin)) < 1e-6 * (n + 1));
    size_t len = flush(&c, buf);
    CHECK(8.0 * (double)len <= exact + 8 + 1e-6 * (n + 1));
    dec_init(&c, buf, len);
    for (int i = 0; i < n; i++) CHECK(decode(&c, ps[i], B) == bits[i]);
    CHECK(c.shifts + 1 == len);
    return len;
}

static void coder_checks(void) {
    static const int Bs[] = {12, 16};
    for (int k = 0; k < 2; k++) {
        int B = Bs[k];
        uint32_t top = (1u << B) - 1;
        min_width = UINT32_MAX;
        worst_loss = 0;
        /* Every bit string up to length 9 under every choice of 4 probabilities, including p = 0. */
        const uint32_t pv[4] = {0, 1, top / 3, top};
        for (int n = 0; n <= 9; n++)
            for (uint32_t b = 0; b < 1u << n; b++)
                for (uint32_t q = 0; q < (n <= 5 ? 1u << (2 * n) : 64u); q++) {
                    uint32_t r = n <= 5 ? q : rnd();
                    for (int i = 0; i < n; i++) { bits[i] = b >> i & 1; ps[i] = pv[r >> (2 * i) & 3]; }
                    roundtrip(n, B);
                }
        /* Long runs: bits drawn from the model, so that total loss can be measured. */
        double lost = 0, bitsum = 0;
        for (int it = 0; it < 60; it++) {
            for (int i = 0; i < MAX; i++) {
                uint32_t u = rnd() & 7;
                ps[i] = u == 0 ? top : u == 1 ? 1 : u < 5 ? top - (rnd() & top) / 64 : rnd() & top;
                bits[i] = (rnd() >> (32 - B)) < ps[i];
            }
            roundtrip(MAX, B);
            lost += exact - ideal;
            bitsum += ideal;
        }
        /* Confident and undecided bits in a fixed pattern. */
        for (int i = 0; i < 4096; i++) { ps[i] = i % 9 ? top : top / 2; bits[i] = i % 9 != 0; }
        roundtrip(4096, B);
        printf("coder B=%d: coder loss %.3g bits per decision on model data (%.3g of output), worst %.3f, "
               "narrowest interval %u\n", B, lost / (60.0 * (double)MAX), lost / bitsum, worst_loss, min_width);
    }
    /* Any bytes decode to some bit string without leaving the interval. */
    for (int it = 0; it < 2000; it++) {
        size_t n = rnd() % 64;
        coder c;
        for (size_t i = 0; i < n; i++) buf[i] = (uint8_t)rnd();
        dec_init(&c, buf, n);
        for (int i = 0; i < 4096; i++) decode(&c, rnd() & 4095, 12);
        CHECK(c.shifts <= 4 * 4096);
    }
}

/* Decisions that squeeze the interval around a byte boundary down to width 2, where the loss is 1 bit, and
   the cheaper split ((hi-lo) >> 12) * p, which starves the likely symbol of a narrow interval. */
static void narrow(void) {
    coder c = {0, UINT32_MAX, 0, NULL, 0, 0};
    const uint32_t T = 0x01000000;                                   /* keep T-1 and T inside */
    int steps = 0;
    while (width_minus_1(&c) > 1) {
        uint32_t best = UINT32_MAX, bp = 0;
        int bb = 0;
        for (uint32_t p = 0; p < 65536; p++) {
            uint32_t mid = split(&c, p, 16);
            if (mid >= T && mid - c.lo < best) { best = mid - c.lo; bp = p; bb = 1; }
            if (mid + 1 < T && c.hi - mid - 1 < best) { best = c.hi - mid - 1; bp = p; bb = 0; }
        }
        CHECK(best < width_minus_1(&c));
        encode(&c, buf, bb, bp, 16);
        CHECK(c.shifts == 0 && ++steps < 100);
    }
    worst_loss = 0;
    encode(&c, buf, 1, 65535, 16);
    CHECK(worst_loss > 0.9999 && worst_loss <= 1 && c.shifts == 4);
    printf("width 2 reached in %d decisions; the next one loses %.5f bits\n", steps, worst_loss);
    uint32_t lo = 0x00FFF800, hi = 0x010007FF;                       /* width 4096 */
    double N = (double)(hi - lo) + 1;
    uint32_t cheap = lo + ((hi - lo) >> 12) * 4095;
    c.lo = lo; c.hi = hi;
    double loss_cheap = log2(4095.0 / 4096 * N / ((double)(cheap - lo) + 1));
    double loss_full = log2(4095.0 / 4096 * N / ((double)(split(&c, 4095, 12) - lo) + 1));
    CHECK(loss_cheap > 11.9 && loss_full <= log2(N / (N - 1)));
    printf("width 4096, p=4095/4096: full product loses %.2g bits, (r >> 12) * p loses %.2f\n",
           loss_full, loss_cheap);
}

/* Floor division by 2^n without shifting a negative value. */
static int32_t asr(int32_t v, int n) { return v >= 0 ? v >> n : ~(~v >> n); }
static void integers(void) {
    for (int32_t v = -70000; v <= 70000; v++)
        for (int n = 0; n <= 16; n++) CHECK(asr(v, n) == (int32_t)floor(ldexp(v, -n)));
    CHECK(asr(INT32_MIN, 31) == -1 && asr(INT32_MAX, 31) == 0 && asr(-1, 5) == -1);
    /* Shift-rate counters never reach 0 or 65536, and stop short of the ends. */
    for (int r = 1; r <= 8; r++) {
        for (uint32_t p = 1; p < 65536; p++) {
            uint32_t up = p + ((65536 - p) >> r), dn = p - (p >> r);
            CHECK(up >= p && up < 65536 && dn <= p && dn >= 1);
        }
        uint32_t a = 32768, b = 32768;
        for (int i = 0; i < 100000; i++) { a += (65536 - a) >> r; b -= b >> r; }
        CHECK(65536 - a == (1u << r) - 1 && b == (1u << r) - 1);
    }
}

/* FORMAT.md 6.3 drops the flush byte when x1 = 0. Every payload of 0..2 bytes is tried: those that end in the
   shortest tail are exactly the encodings, one per bit string. */
static int tail(const coder *c, uint32_t *t) {
    for (int k = 0; k <= 4; k++) {
        uint64_t unit = (uint64_t)1 << (32 - 8 * k), v = (c->lo + unit - 1) / unit * unit;
        if (v <= c->hi) { *t = (uint32_t)v; return k; }
    }
    return -1;
}
static void unique_payload(void) {
    static const uint32_t pat[4][8] = {{32768, 32768, 32768, 32768, 32768, 32768, 32768, 32768},
        {65535, 1, 65535, 1, 65535, 1, 65535, 1}, {60000, 60000, 9, 40000, 65535, 65535, 300, 20000},
        {65535, 65535, 65535, 65535, 65535, 65535, 65535, 65535}};
    long valid = 0;
    for (int q = 0; q < 4; q++)
        for (int n = 1; n <= 8; n++) {
            int got[256] = {0};
            for (uint32_t v = 0; v < 1 + 256 + 65536; v++) {
                uint8_t in[2] = {0}, again[40];
                size_t len = v == 0 ? 0 : v <= 256 ? 1 : 2;
                if (len == 1) in[0] = (uint8_t)(v - 1);
                if (len == 2) { in[0] = (uint8_t)((v - 257) >> 8); in[1] = (uint8_t)(v - 257); }
                coder d, e = {0, UINT32_MAX, 0, NULL, 0, 0};
                uint32_t s = 0, t;
                dec_init(&d, in, len);
                for (int i = 0; i < n; i++) s = s << 1 | (uint32_t)decode(&d, pat[q][i], 16);
                int k = tail(&d, &t);
                CHECK(k == 0 || k == 1);                             /* never 2..4: the top bytes differ */
                if (len != d.shifts + (size_t)k || d.x != t) continue;
                got[s]++;
                valid++;
                for (int i = 0; i < n; i++) encode(&e, again, s >> (n - 1 - i) & 1, pat[q][i], 16);
                CHECK(e.shifts == d.shifts && !memcmp(again, in, e.shifts));
            }
            for (uint32_t s = 0; s < 1u << n; s++) {
                coder e = {0, UINT32_MAX, 0, NULL, 0, 0};
                uint32_t t;
                for (int i = 0; i < n; i++) encode(&e, buf, s >> (n - 1 - i) & 1, pat[q][i], 16);
                CHECK(got[s] == (e.shifts + (size_t)tail(&e, &t) <= 2));
            }
        }
    printf("payloads: %ld valid ones of up to 2 bytes, one per bit string\n", valid);
}

/* Limits of FORMAT.md 6.4 and 6.8 with 24 inputs: 23 of at most 2816 and one of 256. */
static void limits(void) {
    CHECK((int64_t)(23 * 2816 + 256) * 32768 < INT64_C(1) << 31);
    CHECK((int64_t)24 * 2816 * 32768 >= INT64_C(1) << 31);           /* the constant input must stay small */
    CHECK((65535 * 14) >> 5 == 28671 && asr(-65535 * 14, 5) == -28672);
    CHECK((1 + 3 * 0 + 2) >> 2 == 0 && (4 * 65535 + 2) >> 2 == 65535);   /* final p: 0 occurs, 65536 does not */
    static const int n[] = {0, 1, 2, 30, 1023};
    for (int i = 0; i < 5; i++) {
        const int64_t rec = (1 << 17) / (2 * n[i] + 3);
        for (int32_t p = 0; p < 1 << 22; p++) {
            const int32_t up = p + (int32_t)((((1 << 22) - p) * rec) >> 16);
            const int32_t dn = p - (int32_t)((p * rec + 65535) >> 16);       /* floor of a negative product */
            CHECK(up >= p && up < 1 << 22 && dn >= 0 && dn <= p);
        }
    }
}

int main(void) {
    coder_checks();
    narrow();
    integers();
    unique_payload();
    limits();
    printf("coder: round trips, length identity, one-byte flush, corrupt input, integer primitives ok\n");
    return 0;
}
