/* R54: words as codes of one or two bytes before the block transform.
   words FILE... ; environment: CHUNK (MiB, 16), ONE (share of code bytes used alone, percent, 30), MINC (least count, 6), T (threads, 10), RUNS (7), FREE (a byte value used
   less often than n / FREE gives way to a code, 3000), ORDER (0 by letters, 1 by reversed letters, 2 by count)
   cc -std=gnu17 -O2 -Iinclude -Isrc -isystem third_party/xxhash research/rc2/words.c build/libaer.a -lpthread -lm */
#include "bwt/bwt.h"
#include "par.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static int env(const char *n, int d) { const char *s = getenv(n); return s ? atoi(s) : d; }
typedef uint8_t u8; typedef uint32_t u32;
enum { HB = 20, MAXW = 40, PARTS = 32, SLACK = 64 };
static int up(u8 c) { return c >= 'A' && c <= 'Z'; }
static int low(u8 c) { return c >= 'a' && c <= 'z'; }
static int letter(u8 c) { return up(c) || low(c) || c >= 128; }

typedef struct { u8 w[MAXW]; u8 len; u32 count, code; } word;       /* code: 0 none, else 1 + index */
typedef struct { word *v; u32 n, *hash; } dict;
static u32 find(dict *d, const u8 *w, u32 len, int add) {
    u32 h = len;
    for (u32 i = 0; i < len; i++) h = (h ^ w[i]) * 0x9E3779B1u, h ^= h >> 15;
    for (h &= (1u << HB) - 1;; h = (h + 1) & ((1u << HB) - 1)) {
        u32 k = d->hash[h];
        if (!k) {
            if (!add || d->n >= 700000) return 0;
            d->hash[h] = k = ++d->n;
            memset(&d->v[k], 0, sizeof(word));
            memcpy(d->v[k].w, w, len);
            d->v[k].len = (u8)len;
            return k;
        }
        if (d->v[k].len == len && !memcmp(d->v[k].w, w, len)) return k;
    }
}
/* Length of the word at x and its form: 1 if the first letter alone is a capital; w gets it in small letters then. */
static u32 scan(const u8 *x, u32 n, u8 *w, int *cap) {
    u32 k = 0, small = 1;
    while (k < n && letter(x[k])) { if (k < MAXW) w[k] = x[k]; if (k && up(x[k])) small = 0; k++; }
    *cap = k > 1 && small && up(x[0]);
    if (*cap) w[0] |= 32;
    return k;
}
static int g_order;
static dict g_d;
static int by_gain(const void *a, const void *b) {
    const word *p = &g_d.v[*(const u32 *)a], *q = &g_d.v[*(const u32 *)b];
    uint64_t x = (uint64_t)p->count * (p->len), y = (uint64_t)q->count * (q->len);
    return x != y ? (x < y ? 1 : -1) : memcmp(p->w, q->w, MAXW);
}
static int by_count(const void *a, const void *b) {
    const word *p = &g_d.v[*(const u32 *)a], *q = &g_d.v[*(const u32 *)b];
    return p->count != q->count ? (p->count < q->count ? 1 : -1) : memcmp(p->w, q->w, MAXW);
}
static int by_name(const void *a, const void *b) {
    const word *p = &g_d.v[*(const u32 *)a], *q = &g_d.v[*(const u32 *)b];
    if (g_order == 2) return by_count(a, b);
    if (g_order == 1) for (u32 i = 0;; i++) {
        int c = i < p->len ? p->w[p->len - 1 - i] : -1, e = i < q->len ? q->w[q->len - 1 - i] : -1;
        if (c != e) return c - e;
        if (c < 0) return 0;
    }
    return memcmp(p->w, q->w, MAXW);
}
/* y: number of codes (4), code byte count and list, one-byte codes, parts (offsets in y and x), the words, the coded text. */
typedef struct { u32 at, to; } part;
static u32 encode(const u8 *x, u32 n, u8 *y, u32 *words) {
    static u8 w[MAXW + 1];
    int cap;
    memset(g_d.hash, 0, sizeof(u32) << HB);
    g_d.n = 0;
    u32 freq[256] = {0};
    for (u32 i = 0; i < n; i++) freq[x[i]]++;
    for (u32 i = 0; i < n;) {
        if (!letter(x[i])) { i++; continue; }
        u32 k = scan(x + i, n - i, w, &cap);
        if (k > 1 && k <= MAXW) { u32 e = find(&g_d, w, k, 1); if (e) g_d.v[e].count++; }
        i += k;
    }
    /* code bytes: the rarest values; the first two are escape and capital */
    u8 cb[256]; u32 K = 0; int used[256] = {0};
    u32 lim = n / (u32)env("FREE", 3000);
    for (;;) {
        int best = -1;
        for (int c = 0; c < 256; c++) if (!used[c] && freq[c] <= lim && (best < 0 || freq[c] < freq[best])) best = c;
        if (best < 0) break;
        used[best] = 1; cb[K++] = (u8)best;
    }
    if (K < 24) return 0;
    for (u32 i = 1; i < K; i++) for (u32 j = i; j && cb[j] < cb[j - 1]; j--) { u8 t = cb[j]; cb[j] = cb[j - 1]; cb[j - 1] = t; }
    u32 C = K - 2, one = C * (u32)env("ONE", 30) / 100, two = (C - one) * C, minc = (u32)env("MINC", 6), m = 0;
    const u8 *cd = cb + 2;
    u32 *o = malloc((g_d.n + 1) * sizeof *o);
    for (u32 i = 1; i <= g_d.n; i++) if (g_d.v[i].count >= minc && (g_d.v[i].count - 1) * (g_d.v[i].len - 1u) > g_d.v[i].len + 8u) o[m++] = i;
    qsort(o, m, sizeof *o, by_gain);
    if (m > one + two) m = one + two;
    qsort(o, m, sizeof *o, by_count);
    if (one > m) one = m;
    g_order = env("ORDER", 0);
    qsort(o, one, sizeof *o, by_name);
    qsort(o + one, m - one, sizeof *o, by_name);
    for (u32 i = 0; i < m; i++) g_d.v[o[i]].code = i + 1;
    u8 *p = y;
    memcpy(p, &m, 4); memcpy(p + 4, &one, 4); p[8] = (u8)K; memcpy(p + 9, cb, K); p += 9 + K;
    u8 *parts = p; p += PARTS * sizeof(part);
    for (u32 i = 0; i < m; i++) { memcpy(p, g_d.v[o[i]].w, g_d.v[o[i]].len); p += g_d.v[o[i]].len; *p++ = '\n'; }
    free(o);
    part q[PARTS]; u32 np = 1; q[0] = (part){(u32)(p - y), 0};
    int last = 0;                                       /* 0 no word before, 1 a word in letters, 2 a code */
    for (u32 i = 0; i < n;) {
        if (!last && np < PARTS && i >= (uint64_t)n * np / PARTS && !(i && letter(x[i - 1]))) q[np++] = (part){(u32)(p - y), i};
        if (letter(x[i])) {
            u32 k = scan(x + i, n - i, w, &cap), e = k > 1 && k <= MAXW ? find(&g_d, w, k, 0) : 0, c = e ? g_d.v[e].code : 0;
            int was = last;
            if (c) {
                if (cap) *p++ = cb[1];
                if (--c < one) *p++ = cd[c]; else c -= one, *p++ = cd[one + c / C], *p++ = cd[c % C];
                last = 2;
            } else {
                for (u32 j = 0; j < k; j++) { if (used[x[i + j]]) *p++ = cb[0]; *p++ = x[i + j]; }
                last = 1;
            }
            (void)was;
            i += k;
            /* one space, then a word, one of the two coded: left out */
            if (i + 1 < n && x[i] == ' ' && letter(x[i + 1])) {
                int nc = 0;
                if (last == 1) { u32 k2 = scan(x + i + 1, n - i - 1, w, &cap), e2 = k2 > 1 && k2 <= MAXW ? find(&g_d, w, k2, 0) : 0; nc = e2 && g_d.v[e2].code; }
                if (last == 2 || nc) { i++; continue; }
            }
            continue;
        }
        if (used[x[i]]) *p++ = cb[0];
        *p++ = x[i++];
        last = 0;
    }
    while (np < PARTS) q[np++] = (part){(u32)(p - y), n};
    memcpy(parts, q, sizeof q);
    *words = m;
    return (u32)(p - y);
}
typedef struct { u8 w[MAXW + 8]; } slot;
typedef struct { const u8 *y; u8 *x; u32 ny, n, one, C; part q[PARTS]; slot *s; u8 *len, kind[256], idx[256]; int bad; } dec;
static void part_job(void *c, unsigned j, unsigned t) {
    dec *d = c; (void)t;
    u32 i = d->q[j].at, end = j + 1 < PARTS ? d->q[j + 1].at : d->ny, one = d->one, C = d->C;
    u8 *p = d->x + d->q[j].to, *stop = d->x + (j + 1 < PARTS ? d->q[j + 1].to : d->n), flip = 0;
    const u8 *y = d->y;
    u32 pend = 0, lit = 0;
    u8 tail[SLACK + MAXW];
    while (i < end) {
        u8 c0 = y[i++], k = d->kind[c0];
        if (k < 2) { lit_:; p -= pend & (k ^ 1); *p++ = c0; pend = 0; lit = k; continue; }  /* 0 other, 1 letter */
        if (k == 2) { u32 e = d->idx[c0]; if (e >= one) e = one + (e - one) * C + d->idx[y[i++]];
            const slot *s = &d->s[e]; u32 l = d->len[e];
            *p = ' '; p += lit;
            if (stop - p > MAXW + 8) { memcpy(p, s, 16); if (l > 15) memcpy(p + 16, s->w + 16, 32); }
            else { memcpy(tail, s, MAXW + 8); u32 room = (u32)(stop - p); memcpy(p, tail, l + 1 < room ? l + 1 : room); }
            *p ^= flip; flip = 0; p += l + 1; pend = 1; lit = 0; continue; }
        if (k == 3) { flip = 32; continue; }
        c0 = y[i++]; k = (u8)letter(c0); goto lit_;
    }
    p -= pend;
    if (p != stop) d->bad = 1;
}
static int decode(dec *d, const u8 *y, u32 ny, u8 *x, u32 n, int threads) {
    u32 m; memcpy(&m, y, 4); memcpy(&d->one, y + 4, 4);
    u32 K = y[8]; const u8 *cb = y + 9, *p = y + 9 + K;
    d->y = y; d->ny = ny; d->x = x; d->n = n; d->C = K - 2; d->bad = 0;
    for (int c = 0; c < 256; c++) d->kind[c] = (u8)letter((u8)c);
    d->kind[cb[0]] = 4; d->kind[cb[1]] = 3;
    for (u32 i = 2; i < K; i++) d->kind[cb[i]] = 2, d->idx[cb[i]] = (u8)(i - 2);
    memcpy(d->q, p, sizeof d->q); p += sizeof d->q;
    for (u32 i = 0; i < m; i++) { const u8 *e = memchr(p, '\n', MAXW + 1); u32 l = (u32)(e - p); memcpy(d->s[i].w, p, l); d->s[i].w[l] = ' '; d->len[i] = (u8)l; p = e + 1; }
    par_for(threads, PARTS, part_job, d);
    return !d->bad;
}
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
int main(int argc, char **argv) {
    u32 N = (u32)env("CHUNK", 16) << 20;
    int T = env("T", 10), R = env("RUNS", 7);
    g_d.v = malloc(sizeof(word) * 700002); g_d.hash = malloc(sizeof(u32) << HB);
    u8 *x = malloc(N + SLACK), *y = malloc(2 * (size_t)N + (1 << 20)), *z = malloc(N + N / 8 + (1 << 20)), *b = malloc(2 * (size_t)N + (1 << 20)), *r = malloc(N + SLACK);
    void *mem = malloc(aer_bwt_decode_memory(1 << 24, T));
    dec d = {.s = malloc(65536 * sizeof(slot)), .len = malloc(65536)};
    printf("%-22s %9s %9s %9s %6s %6s %7s | ms: %7s %7s = %5s + %5s\n", "file", "symbols", "of", "bytes", "before", "gain%", "words", "before", "now", "bwt", "words");
    double S[6] = {0};
    for (int a = 1; a < argc; a++) {
        FILE *f = fopen(argv[a], "rb"); if (!f) continue;
        double s[7] = {0}; u32 n, words = 0, wsum = 0;
        while ((n = (u32)fread(x, 1, N, f)) >= 8192) {
            u32 ny = encode(x, n, y, &words);
            if (getenv("DUMP")) {                       /* only write the codes, for other coders */
                char o[1024]; snprintf(o, sizeof o, "%s/%s.%u", getenv("DUMP"), strrchr(argv[a], '/') + 1, wsum++);
                FILE *g = fopen(o, "wb"); if (!g || !ny || fwrite(y, 1, ny, g) != ny || fclose(g)) return 8;
                if (decode(&d, y, ny, r, n, T) && !memcmp(r, x, n)) continue;
                return 9;
            }
            if (!ny || ny > 1 << 24) { fprintf(stderr, "%s: no transform\n", argv[a]); break; }
            wsum += words;
            double t0[64], t1[64], t2[64];
            size_t z0 = 0, z1 = 0; double base = 0;
            for (u32 at = 0; at < n; at += 1 << 24) {
                u32 q = n - at < 1 << 24 ? n - at : 1 << 24;
                if (q < BWT_MIN_RAW) { z0 += q; continue; }
                size_t zz = aer_bwt_encode(&(aer_allocator){0}, T, 0, x + at, q, z, N + (1 << 20)); z0 += zz;
                for (int i = 0; i < R; i++) { double t = now(); if (aer_bwt_decode(mem, T, z, zz, r, q)) return 3; t0[i] = now() - t; if (memcmp(r, x + at, q)) return 4; }
                qsort(t0, (size_t)R, sizeof(double), cmpd); base += t0[R / 2];
            }
            z1 = aer_bwt_encode(&(aer_allocator){0}, T, 0, y, ny, z, N + (1 << 20));
            for (int i = 0; i < R; i++) {
                double t = now(); if (aer_bwt_decode(mem, T, z, z1, b, ny)) return 5; t1[i] = now() - t;
                t = now(); if (!decode(&d, b, ny, r, n, T)) { fprintf(stderr, "bad part\n"); return 6; } t2[i] = now() - t;
                if (memcmp(r, x, n)) { u32 k = 0; while (r[k] == x[k]) k++; fprintf(stderr, "differs at %u of %u\n", k, n); return 7; }
            }
            qsort(t1, (size_t)R, sizeof(double), cmpd); qsort(t2, (size_t)R, sizeof(double), cmpd);
            s[0] += ny; s[1] += n; s[2] += (double)z1; s[3] += (double)z0; s[4] += base; s[5] += t1[R / 2]; s[6] += t2[R / 2];
        }
        fclose(f);
        const char *nm = strrchr(argv[a], '/'); nm = nm ? nm + 1 : argv[a];
        if (s[1] > 0) printf("%-22s %9.0f %9.0f %9.0f %9.0f %6.2f %7u | %7.1f %7.1f = %5.1f + %5.1f\n", nm, s[0], s[1], s[2], s[3], 100 * (s[2] / s[3] - 1), wsum, 1e3 * s[4], 1e3 * (s[5] + s[6]), 1e3 * s[5], 1e3 * s[6]);
        fflush(stdout);
        S[0] += s[0]; S[1] += s[1]; S[2] += s[2]; S[3] += s[3]; S[4] += s[4]; S[5] += s[5] + s[6];
    }
    printf("SUM symbols %.3f  bytes %.0f before %.0f (%.2f%%)  ms %.1f before %.1f (%.1f%%)\n", S[0] / S[1], S[2], S[3], 100 * (S[2] / S[3] - 1), 1e3 * S[5], 1e3 * S[4], 100 * (S[5] / S[4] - 1));
    return 0;
}
