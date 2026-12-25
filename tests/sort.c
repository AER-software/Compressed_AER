/* Both suffix sorters agree, on contents with long ties, zeros at the end and every small length. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bwt/sort.h"

static void *get(void *o, size_t n) { (void)o; return malloc(n ? n : 1); }
static void put(void *o, void *p) { (void)o; free(p); }
static uint32_t seed = 7;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
enum { MOST = 3000000, KINDS = 7 };

int main(void) {
    static const aer_allocator heap = {get, put, NULL};
    uint8_t *x = malloc(MOST);
    uint32_t *a = malloc(MOST * 4ul), *b = malloc(MOST * 4ul), done = 0, all = 0;
    if (!x || !a || !b) return 2;
    for (int kind = 0; kind < KINDS; kind++)
        for (uint32_t n = 1; n <= MOST; n = n < 400 ? n + 1 + n / 40 : n < 200000 ? n * 7 : n == MOST ? MOST + 1 : MOST) {
            for (uint32_t i = 0; i < n; i++) {
                uint32_t r = rnd() >> 9;
                switch (kind) {
                case 0: x[i] = 0; break;
                case 1: x[i] = (uint8_t)r; break;
                case 2: x[i] = (uint8_t)(i % 251); break;                                   /* a period */
                case 3: x[i] = i >= 90000 ? x[i - 90000] : (uint8_t)r; break;               /* long copies */
                case 4: x[i] = i > n - n / 9 ? 0 : (uint8_t)(r & 127); break;               /* zeros at the end */
                case 5: x[i] = i > 999 && i % 5000 ? x[i - 777 - i / 5000 % 200] : (uint8_t)r; break;
                default: x[i] = (uint8_t)(r % 40 ? 'a' + i % 23 : 0);                       /* zeros in between */
                }
            }
            if (kind == 6 && n > 300) memset(x + n - 200, 0, 200);
            if (!aer_induced_sort(&heap, x, n, a)) return 2;
            for (int threads = 1; threads < 10; threads += 6) {
                all++;
                if (!aer_suffix_sort(&heap, threads, x, n, b)) continue;                     /* it may give up */
                done++;
                if (memcmp(a, b, n * 4ul)) { printf("FAIL sort kind %d n %u threads %d\n", kind, n, threads); return 1; }
            }
        }
    if (done < all / 2) { printf("FAIL only %u of %u sorted\n", done, all); return 1; }
    printf("sort: ok, %u of %u sorted in parallel\n", done, all);
    free(x); free(a); free(b);
    return 0;
}
