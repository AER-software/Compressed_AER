/* Word codes: exact, the same with any number of threads, and safe on damaged input. words FILE... also reports sizes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "words.h"
#include "lza/lza.h"

static void *get(void *o, size_t n) { (void)o; return malloc(n ? n : 1); }
static void put(void *o, void *p) { (void)o; free(p); }
static const aer_allocator heap = {get, put, NULL};
static uint32_t seed = 7;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static word_book book;
static uint8_t *room;

static void fail(const char *what, int k) { printf("words: %s, case %d\n", what, k); exit(1); }
static int check(const uint8_t *x, uint32_t n, int k) {
    coded_text t[2];
    int r = words_encode(&heap, 1, x, n, &t[0]);
    if (r < 0 || words_encode(&heap, 7, x, n, &t[1]) != r) fail("status", k);
    if (!r) return 0;
    if (t[0].n != t[1].n || t[0].blocks != t[1].blocks || memcmp(t[0].y, t[1].y, t[0].n) || memcmp(t[0].cut, t[1].cut, (t[0].blocks + 1) * 4ul)) fail("threads change the result", k);
    if (!words_open(&book, t[0].y, t[0].cut[1])) fail("dictionary", k);
    uint32_t at = 0;
    for (uint32_t j = 1; j < t[0].blocks; j++) {
        uint32_t m = t[0].cut[j + 1] - t[0].cut[j];
        size_t l = words_expand(&book, t[0].y + t[0].cut[j], m, room);
        if (!m || m > LZA_MAX_RAW || l > n - at || memcmp(room, x + at, l)) fail("text", k);
        at += (uint32_t)l;
    }
    if (at != n) fail("length", k);
    /* Damage: any result is fine, sanitizers watch. The copies have exact sizes. */
    for (int d = 0; d < 60; d++) {
        uint32_t j = d & 1 ? 0 : 1 + rnd() % (t[0].blocks - 1), m = t[0].cut[j + 1] - t[0].cut[j];
        if (d % 3 == 2) m = 1 + rnd() % m;
        uint8_t *y = malloc(m);
        memcpy(y, t[0].y + t[0].cut[j], m);
        for (int i = 0; i < 1 + d % 9; i++) y[rnd() % (d % 5 ? m : m < 300 ? m : 300)] = (uint8_t)rnd();
        if (j) (void)words_expand(&book, y, m, room);
        else if (words_open(&book, y, m) && t[0].blocks > 1) (void)words_expand(&book, t[0].y + t[0].cut[1], t[0].cut[2] - t[0].cut[1], room);
        free(y);
        if (!words_open(&book, t[0].y, t[0].cut[1])) fail("dictionary again", k);
    }
    int coded = (int)((uint64_t)t[0].n * 100 / n);
    words_free(&heap, &t[0]);
    words_free(&heap, &t[1]);
    return coded;
}
int main(int argc, char **argv) {
    uint32_t most = argc > 1 ? 1u << 26 : 6000000, used = 0, cases = 0;
    uint8_t *x = malloc(most);
    room = malloc(WORDS_TEXT + 64);
    if (!x || !room) return 2;
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (!f) return 2;
        for (uint32_t n; (n = (uint32_t)fread(x, 1, most, f)) > 0;) printf("%s %u: %d%%\n", argv[i], n, check(x, n, -i));
        fclose(f);
    }
    if (argc > 1) return 0;
    for (int k = 0; k < 120; k++) {
        uint32_t n = k % 10 == 9 ? most - rnd() % 9 : 1u << 15 | rnd() % 400000, i = 0;
        unsigned vocabulary = 20u << k % 9, style = (unsigned)k % 8;
        uint32_t base = rnd() | 1;
        while (i < n) {
            uint32_t w = rnd() % vocabulary * (rnd() % 100 + 1) / 100, h = (w + 7) * base, l = style == 6 ? 30 + h % 14 : 1 + (h >> 8) % 11;
            for (uint32_t j = 0; j < l && i < n; j++) {
                h = h * 1103515245 + 12345;
                x[i++] = (uint8_t)((style == 5 ? 160 : 'a') + (h >> 16) % 26);
                if (!j && rnd() % 9 == 0 && style != 5) x[i - 1] = (uint8_t)(x[i - 1] - 32);
            }
            if (i < n) x[i++] = style == 7 && rnd() % 999 ? 'q' : (uint8_t)(rnd() % 12 ? ' ' : ",.\n  -\t(;0%"[rnd() % 11]);
            if (style == 4 && i < n && rnd() % 20 == 0) x[i++] = (uint8_t)rnd();
            if (style == 3 && rnd() % 5000 == 0) for (uint32_t j = rnd() % 70000; j-- && i < n;) x[i++] = "x \0"[j % (1 + base % 3)];
        }
        used += check(x, n, k) > 0;
        cases++;
    }
    free(x);
    free(room);
    if (used < cases / 2) fail("too few cases coded", (int)used);
    printf("words: ok, %u of %u contents coded\n", used, cases);
    return 0;
}
