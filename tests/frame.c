/* Public API: round trips under random chunking, limits, truncation, corruption, allocator failure. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aer.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static uint32_t seed = 1;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }

enum { MAXN = 300000 };
static uint8_t x[MAXN], y[MAXN + 4096], w[MAXN + 1], v0[MAXN + 4096];
static unsigned long checks;

static void fill(int kind, size_t n) {
    for (size_t i = 0; i < n; i++) switch (kind) {
    case 0: x[i] = (uint8_t)rnd(); break;
    case 1: x[i] = 0; break;
    case 2: x[i] = (uint8_t)"line of log 0123456789\r\n"[i % 24]; break;
    case 3: x[i] = i > 700 && rnd() % 50 ? x[i - 1 - rnd() % 3 * 233] : (uint8_t)rnd(); break;
    default: x[i] = i / 5000 % 2 ? (uint8_t)rnd() : 'z';
    }
}

static size_t stream_encode(size_t n, const aer_params *p, unsigned chunk) {
    aer_enc *e;
    size_t i = 0, o = 0, used, made;
    CHECK(aer_enc_new(&e, p) == AER_OK);
    aer_status s;
    while (i < n) {
        size_t a = rnd() % chunk, b = rnd() % chunk;
        if (a > n - i) a = n - i;
        if (b > sizeof y - o) b = sizeof y - o;
        s = aer_enc_update(e, x + i, a, &used, y + o, b, &made);
        CHECK(s >= 0 && used <= a && made <= b && (s == AER_MORE || used == a));
        i += used; o += made;
    }
    do {
        size_t b = rnd() % chunk;
        s = aer_enc_finish(e, y + o, b, &made);
        CHECK(s >= 0 && made <= b);
        o += made;
    } while (s == AER_MORE);
    CHECK(aer_enc_finish(e, NULL, 0, &made) == AER_OK && !made);
    aer_enc_free(e);
    return o;
}

static void stream_decode(size_t z, size_t n, unsigned chunk) {
    aer_dec *d;
    aer_limits l;
    size_t i = 0, o = 0, used, made;
    aer_limits_init(&l);
    CHECK(aer_dec_new(&d, &l) == AER_OK);
    aer_status s;
    do {
        size_t a = rnd() % chunk, b = rnd() % chunk;
        if (a > z - i) a = z - i;
        if (b > n - o) b = n - o;
        s = aer_dec_update(d, y + i, a, &used, w + o, b, &made);
        CHECK(s >= 0 && used <= a && made <= b);
        i += used; o += made;
    } while (s == AER_MORE);
    CHECK(aer_dec_finish(d) == AER_OK && i == z && o == n && !memcmp(x, w, n));
    aer_dec_free(d);
    checks++;
}

static void round_trips(void) {
    static const size_t sizes[] = {0, 1, 2, 3, 255, 1023, 1024, 1025, 4096, 65537, MAXN};
    static const int levels[] = {0, 1, 5, 9, 10, 11, 12};
    aer_limits l;
    aer_limits_init(&l);
    for (int kind = 0; kind < 5; kind++)
        for (size_t s = 0; s < sizeof sizes / sizeof *sizes; s++)
            for (int v = 0; v < 7; v++)
                for (int shape = 0; shape < 4; shape++) {
                    size_t n = sizes[s], z, m, used;
                    aer_params p;
                    aer_params_init(&p);
                    fill(kind, n);
                    p.level = levels[v];
                    p.threads = l.threads = shape;
                    if (shape == 1) { p.window_log = 10; p.checksum = 0; }
                    if (shape == 2) { p.window_log = 12; p.block_size = 1000; p.reset_blocks = 3; }
                    if (shape == 3) { p.window_log = 16; p.block_size = 65536; }
                    size_t cap = p.block_size == 1000 ? sizeof y : aer_compress_bound(n);
                    CHECK(cap <= sizeof y && aer_encoder_memory(&p));
                    CHECK(aer_encode(y, cap, &z, x, n, &p) == AER_OK);
                    CHECK(aer_decode(w, n, &m, y, z, &used, &l) == AER_OK);
                    CHECK(m == n && used == z && !memcmp(x, w, n));
                    checks++;
                    stream_decode(z, n, n < 100 ? 4 : 7000);
                    p.content_size = n;                 /* how the input is cut must not change the frame */
                    memcpy(v0, y, z);
                    CHECK(stream_encode(n, &p, n < 100 ? 4 : 7000) == z && !memcmp(v0, y, z));
                    p.content_size = UINT64_MAX;
                    z = stream_encode(n, &p, n < 100 ? 4 : 7000);
                    stream_decode(z, n, 100000);
                }
}

static void failures(int level, unsigned step) {
    size_t z, m, used;
    aer_params p;
    aer_limits l;
    aer_params_init(&p);
    aer_limits_init(&l);
    p.level = level;
    p.block_size = 1024;
    fill(2, 5000);
    CHECK(aer_encode(y, sizeof y, &z, x, 5000, &p) == AER_OK && z < 1000);
    for (size_t k = 0; k < z; k += step) {
        CHECK(aer_decode(w, 5000, &m, y, k, NULL, &l) == AER_E_TRUNCATED && !m);
        checks++;
    }
    for (size_t k = 0; k < z; k += step)    /* the checksum or an earlier check catches every flipped bit */
        for (int b = 0; b < 8; b++) {
            y[k] ^= (uint8_t)(1 << b);
            aer_status s = aer_decode(w, 5000, &m, y, z, &used, &l);
            CHECK(s < 0 || (s == AER_OK && m == 5000 && !memcmp(w, x, m)));
            y[k] ^= (uint8_t)(1 << b);
            checks++;
        }
    y[z - 1] ^= 1;
    CHECK(aer_decode(w, 5000, &m, y, z, NULL, &l) == AER_E_CHECKSUM);
    y[z - 1] ^= 1;
    CHECK(aer_decode(w, 4999, &m, y, z, NULL, &l) == AER_E_OUTPUT_LIMIT);
    l.max_output = 4999;
    CHECK(aer_decode(w, 5000, &m, y, z, NULL, &l) == AER_E_OUTPUT_LIMIT);
    aer_limits_init(&l);
    l.max_memory = 4096;
    CHECK(aer_decode(w, 5000, &m, y, z, NULL, &l) == AER_E_MEMORY_LIMIT);
    CHECK(aer_encode(y, 20, &z, x, 5000, &p) == AER_E_OUTPUT_LIMIT && !z);

    aer_params bad = p;
    bad.level = 99;
    CHECK(aer_encode(y, sizeof y, &z, x, 1, &bad) == AER_E_PARAM);
    bad = p; bad.window_log = 9;
    CHECK(aer_encode(y, sizeof y, &z, x, 1, &bad) == AER_E_PARAM && !aer_encoder_memory(&bad));
    bad = p; bad.window_log = 10; bad.block_size = 2048;
    CHECK(aer_encode(y, sizeof y, &z, x, 1, &bad) == AER_E_PARAM);
    bad = p; bad.content_size = 7;
    CHECK(aer_encode(y, sizeof y, &z, x, 6, &bad) == AER_E_PARAM);
    CHECK(aer_encode(y, sizeof y, &z, x, 8, &bad) == AER_E_PARAM);
}

/* Once the decode budget is overspent, later RESET blocks must not get a stronger model than the first. */
static void planner(void) {
    enum { N = 6 << 20, BLOCK = 1 << 20 };
    static const char hex[] = "0123456789abcdef";
    uint8_t *a = malloc(N), *b = malloc(N + 4096);
    aer_params p;
    aer_block_info f;
    aer_frame_info h;
    size_t z;
    CHECK(a && b);
    for (int i = 0; i < N; i++) a[i] = (uint8_t)hex[rnd() & 15];   /* no matches: every byte is mixed */
    aer_params_init(&p);
    p.block_size = BLOCK;
    p.reset_blocks = 1;
    CHECK(aer_encode(b, N + 4096, &z, a, N, &p) == AER_OK);
    CHECK(aer_read_frame_info(b, z, &h) == AER_OK);
    unsigned model = 3;
    for (size_t i = h.header_size;; i += f.header_size + f.payload_len) {
        CHECK(aer_read_block_info(b + i, z - i, &f) == AER_OK && f.type == 3 && f.reset);
        CHECK((unsigned)b[i + f.header_size] >> 4 <= model);
        model = b[i + f.header_size] >> 4;
        if (f.last) break;
    }
    CHECK(model == 0);
    free(a);
    free(b);
}

/* Blocks that end up RAW cost the decoder nothing: text behind random bytes gets the plan it would get alone. */
static unsigned text_model(const uint8_t *a, size_t n, size_t skip, unsigned *thr) {
    uint8_t *b = malloc(n + 4096);
    aer_params p;
    aer_block_info f;
    aer_frame_info h;
    size_t z;
    aer_params_init(&p);
    CHECK(b && aer_encode(b, n + 4096, &z, a, n, &p) == AER_OK && aer_read_frame_info(b, z, &h) == AER_OK);
    size_t i = h.header_size, raw = 0;
    for (;; i += f.header_size + f.payload_len, raw += f.raw_len) {
        CHECK(aer_read_block_info(b + i, z - i, &f) == AER_OK);
        if (raw >= skip) break;
        CHECK(f.type == 0);
    }
    CHECK(f.type == 3);
    unsigned model = b[i + f.header_size] >> 4;
    *thr = b[i + f.header_size + 1];
    free(b);
    return model;
}
static void raw_plan(void) {
    enum { TEXT = 1 << 20, NOISE = 4 << 20 };
    static const char *const word[8] = {"alpha ", "beta, ", "gamma ", "delta\n", "= 12; ", "(x) ", "if ", "return "};
    uint8_t *a = malloc(NOISE + TEXT);
    unsigned t0, t1;
    CHECK(a);
    for (size_t i = 0; i < NOISE; i++) a[i] = (uint8_t)(rnd() >> 11);
    for (size_t i = NOISE; i < NOISE + TEXT;)
        for (const char *s = word[rnd() >> 9 & 7]; *s && i < NOISE + TEXT; s++) a[i++] = (uint8_t)*s;
    unsigned alone = text_model(a + NOISE, TEXT, 0, &t0), behind = text_model(a, NOISE + TEXT, NOISE, &t1);
    CHECK(behind >= alone && (behind > alone || t1 >= t0));
    /* the same noise again and again is flagged, not stored, and has to be paid for */
    for (size_t i = 4096; i < NOISE; i++) a[i] = a[i - 4096];
    unsigned again = text_model(a, NOISE + TEXT, 0, &t1);
    CHECK(again <= behind);
    free(a);
}

/* A frame that restarts the CM state every few bytes would cost milliseconds per block, so the encoder spreads the RESETs. */
static void restarts(void) {
    enum { BLOCK = 20000 };
    size_t z, at[2], k = 0, m;
    aer_params p;
    aer_limits l;
    aer_block_info b;
    aer_frame_info h;
    aer_params_init(&p);
    aer_limits_init(&l);
    p.block_size = BLOCK;
    p.reset_blocks = 1;
    fill(2, 120000);
    CHECK(aer_encode(y, sizeof y, &z, x, 120000, &p) == AER_OK);
    CHECK(aer_decode(w, MAXN, &m, y, z, NULL, &l) == AER_OK && m == 120000 && !memcmp(x, w, m));
    CHECK(aer_read_frame_info(y, z, &h) == AER_OK);
    size_t raw = 0;
    for (size_t i = h.header_size; raw < 120000; i += b.header_size + b.payload_len) {
        CHECK(aer_read_block_info(y + i, z - i, &b) == AER_OK && b.type == 3);   /* never RAW for want of a model */
        if (b.reset) { CHECK(k < 2); at[k++] = raw; }
        raw += b.raw_len;
    }
    CHECK(k == 2 && at[0] == 0 && at[1] == 80000);

    /* The same first block twice in a row: valid alone, not that soon again. */
    size_t i = h.header_size;
    CHECK(aer_read_block_info(y + i, z - i, &b) == AER_OK);
    size_t len = b.header_size + b.payload_len;
    CHECK(i + 2 * len <= sizeof v0);
    static const uint8_t head[6] = {'A', 'E', 'R', 1, 0, 17};
    p = (aer_params){.level = 0, .window_log = 17, .content_size = UINT64_MAX};
    CHECK(aer_encode(v0, sizeof v0, &m, x, 1, &p) == AER_OK && !memcmp(v0, head, 6));
    memcpy(v0 + 7, y + i, len);
    v0[7] |= 128;
    CHECK(aer_decode(w, MAXN, &m, v0, 7 + len, NULL, &l) == AER_OK && m == BLOCK);
    v0[7] &= 127;
    memcpy(v0 + 7 + len, y + i, len);
    v0[7 + len] |= 128;
    CHECK(aer_decode(w, MAXN, &m, v0, 7 + 2 * len, NULL, &l) == AER_E_CORRUPT);
}

/* Random data stored RAW must not cost the text around it its history. */
static void raw_between(void) {
    enum { T = 60000, R = 100000, B = 20000 };
    size_t z, base, m;
    aer_params p;
    aer_limits l;
    aer_params_init(&p);
    aer_limits_init(&l);
    p.block_size = B;
    fill(3, T);
    CHECK(aer_encode(y, sizeof y, &base, x, T, &p) == AER_OK);
    memcpy(x + T + R, x, T);
    for (int i = 0; i < R; i++) x[T + i] = (uint8_t)rnd();
    CHECK(aer_encode(y, sizeof y, &z, x, 2 * T + R, &p) == AER_OK);
    CHECK(aer_decode(w, MAXN, &m, y, z, NULL, &l) == AER_OK && m == 2 * T + R && !memcmp(x, w, m));
    CHECK(z < R + base + base / 4);
    memmove(x, x + T, R + T);                 /* random first: the model starts later, without a RESET */
    CHECK(aer_encode(y, sizeof y, &z, x, T + R, &p) == AER_OK);
    CHECK(aer_decode(w, MAXN, &m, y, z, NULL, &l) == AER_OK && m == T + R && !memcmp(x, w, m));
    CHECK(z < R + base + base / 20);
}

static int live, countdown;
static void *t_alloc(void *o, size_t n) {
    (void)o;
    if (countdown-- == 0) return NULL;
    live++;
    return malloc(n);
}
static void t_free(void *o, void *q) { (void)o; live--; free(q); }

static void allocators(int level) {
    size_t z = 0, m;
    aer_params p;
    aer_limits l;
    aer_params_init(&p);
    aer_limits_init(&l);
    p.level = level;
    p.allocator = l.allocator = (aer_allocator){t_alloc, t_free, NULL};
    fill(2, 5000);
    aer_status s;
    for (int k = 0;; k++) {
        countdown = k;
        s = aer_encode(y, sizeof y, &z, x, 5000, &p);
        CHECK(!live);
        if (s == AER_OK) break;
        CHECK(s == AER_E_NOMEM && k < 100);
    }
    for (int k = 0;; k++) {
        countdown = k;
        s = aer_decode(w, 5000, &m, y, z, NULL, &l);
        CHECK(!live);
        if (s == AER_OK) break;
        CHECK(s == AER_E_NOMEM && k < 100);
    }
    p.allocator.free = NULL;
    CHECK(aer_encode(y, sizeof y, &z, x, 1, &p) == AER_E_PARAM);
}

static size_t held, peak;
static void *c_alloc(void *o, size_t n) {
    (void)o;
    size_t *q = malloc(n + 16);
    if (!q) return NULL;
    *q = n;
    if ((held += n) > peak) peak = held;
    return q + 2;
}
static void c_free(void *o, void *q) {
    (void)o;
    if (q) { held -= ((size_t *)q)[-2]; free((size_t *)q - 2); }
}
/* aer_encoder_memory is an upper bound, also with text, noise and text again, which needs every helper object. */
static void memory(void) {
    static const size_t len[] = {0, 1, 5000, 280000};
    for (int level = 0; level <= 12; level++)
        for (int i = 0; i < 4; i++) {
            size_t z;
            aer_params p;
            aer_params_init(&p);
            p.level = level;
            if (len[i] > 70000) { p.window_log = 15; p.block_size = 20000; }   /* planned in parts */
            p.content_size = len[i];
            p.allocator = (aer_allocator){c_alloc, c_free, NULL};
            fill(2, 280000);
            for (int k = 0; k < 280000; k++) if (k / 40000 & 1) x[k] = (uint8_t)(rnd() >> 9);
            peak = 0;
            CHECK(aer_encode(y, sizeof y, &z, x, len[i], &p) == AER_OK && !held && peak <= aer_encoder_memory(&p));
        }
}

int main(void) {
    memory();
    round_trips();
    failures(9, 1);
    failures(10, 11);
    failures(12, 11);
    planner();
    raw_plan();
    restarts();
    raw_between();
    allocators(9);
    allocators(10);
    allocators(12);
    printf("frame: %lu checks passed\n", checks);
    return 0;
}
