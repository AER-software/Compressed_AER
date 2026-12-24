/* Suffix order by induced sorting (Nong, Zhang, Chan 2009), linear in n whatever the content. One thread. */
#include "sort.h"
#include <string.h>

#define NIL UINT32_MAX
static inline __attribute__((always_inline)) uint32_t at(const void *s, const int wide, uint32_t i) {
    return wide ? ((const uint32_t *)s)[i] : ((const uint8_t *)s)[i];
}
enum { AHEAD = 40 };
#define FETCH(i) do { uint32_t w = sa[i]; const uint8_t *q = (const uint8_t *)s + (size_t)w * (wide ? 4 : 1); if (w != NIL) __builtin_prefetch(q - (wide ? 4 : 1)); } while (0)
/* low, high: starts of the two halves of each bucket, for suffixes larger and smaller than their successor. The kind of suffix v - 1 follows
   from its first two symbols; if they are equal, it is that of v, which shows in the half of the bucket where v was found. */
static inline __attribute__((always_inline)) void induce(const void *s, const int wide, uint32_t n, uint32_t top, const uint32_t *low, const uint32_t *high, uint32_t *b, const uint32_t *lms, uint32_t m, uint32_t *sa) {
    memset(sa, 255, (size_t)n * 4);
    memcpy(b, high, ((size_t)top + 1) * 4);
    for (uint32_t i = 0; i < m; i++) sa[b[at(s, wide, lms[i])]++] = lms[i];
    memcpy(b, low, ((size_t)top + 1) * 4);
    sa[b[at(s, wide, n - 1)]++] = n - 1;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = sa[i];
        if (i + AHEAD < n) FETCH(i + AHEAD);
        if (v == NIL || !v) continue;
        uint32_t c = at(s, wide, v - 1);
        if (c >= at(s, wide, v)) sa[b[c]++] = v - 1;
    }
    memcpy(b, low, ((size_t)top + 2) * 4);
    for (uint32_t i = n; i-- > 0;) {
        uint32_t v = sa[i];
        if (i >= AHEAD) FETCH(i - AHEAD);
        if (v == NIL || !v) continue;
        uint32_t c = at(s, wide, v - 1), d = at(s, wide, v);
        if (c < d || (c == d && b[c + 1] <= i)) sa[--b[c + 1]] = v - 1;
    }
}
/* s: symbols 0..top. */
static void sais(const void *s, int wide, uint32_t n, uint32_t top, uint32_t *sa, uint32_t *work);
static inline __attribute__((always_inline)) void sais_body(const void *s, const int wide, uint32_t n, uint32_t top, uint32_t *sa, uint32_t *work) {
    if (n < 2) { if (n) sa[0] = 0; return; }
    uint32_t *low = work, *high = low + top + 2, *b = high + top + 2, *number = b + top + 2, m = 0;     /* number[i / 2]: marked positions are never neighbours */
    uint8_t *up = (uint8_t *)(number + n / 2 + 1);
    uint32_t *lms = number + n / 2 + n / 4 + 3;             /* at most n / 2 */
    memset(low, 0, ((size_t)top + 2) * 8);
    up[n - 1] = 0;
    for (uint32_t i = n - 1; i-- > 0;) {
        uint32_t c = at(s, wide, i), d = at(s, wide, i + 1);
        up[i] = c == d ? up[i + 1] : c < d;
    }
    for (uint32_t i = 0; i < n; i++) if (up[i]) low[at(s, wide, i) + 1]++; else high[at(s, wide, i)]++;
    for (uint32_t c = 0; c <= top; c++) { high[c] += low[c]; low[c + 1] += high[c]; }
    for (uint32_t i = 1; i < n; i++) if (!up[i - 1] && up[i]) { number[i / 2] = m; lms[m++] = i; }
    induce(s, wide, n, top, low, high, b, lms, m, sa);
    if (!m) return;
    /* Names of the pieces between marked positions, in sorted order. */
    uint32_t *sorted = lms + m, *name = sorted + m, k = 0, last = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = sa[i];
        if (up[v] && v && !up[v - 1]) sorted[k++] = v;
    }
    name[number[sorted[0] / 2]] = 0;
    for (uint32_t i = 1; i < m; i++) {
        uint32_t l = sorted[i - 1], r = sorted[i], nl = number[l / 2] + 1, nr = number[r / 2] + 1;
        uint32_t el = nl < m ? lms[nl] : n, er = nr < m ? lms[nr] : n;
        int same = el - l == er - r;
        if (same) {
            while (l < el && r < n && at(s, wide, l) == at(s, wide, r)) l++, r++;
            same = l == el && l < n && r < n && at(s, wide, l) == at(s, wide, r);
        }
        last += !same;
        name[number[sorted[i] / 2]] = last;
    }
    if (last + 1 < m) sais(name, 1, m, last, sa, name + m);
    else for (uint32_t i = 0; i < m; i++) sa[name[i]] = i;
    for (uint32_t i = 0; i < m; i++) sorted[i] = lms[sa[i]];
    induce(s, wide, n, top, low, high, b, sorted, m, sa);
}
static void sais(const void *s, int wide, uint32_t n, uint32_t top, uint32_t *sa, uint32_t *work) {
    if (wide) sais_body(s, 1, n, top, sa, work);
    else sais_body(s, 0, n, top, sa, work);
}
/* One level takes at most 3 (top + 2) + 0.75 n + 3 + 1.5 n entries; below the first one n halves and top < n: 2.25 n + 5.25 (n / 2 + n / 4 + ...). */
static size_t work_size(uint32_t n) { return ((size_t)n * 15 / 2 + 4096) * 4; }
size_t aer_induced_sort_memory(uint32_t n) { return work_size(n); }
int aer_induced_sort(const aer_allocator *a, const uint8_t *x, uint32_t n, uint32_t *sa) {
    uint32_t *work = aer_alloc(a, work_size(n));
    if (work) sais(x, 0, n, 255, sa, work);
    aer_dealloc(a, work);
    return work != NULL;
}
