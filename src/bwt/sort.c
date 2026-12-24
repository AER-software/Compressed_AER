/* Suffix order of a block: counting sort by two bytes, then every bucket on its own by 8 bytes at a time. A suffix that is a prefix of
   another one comes first. The buckets are independent, so they are sorted in parallel. */
#include "sort.h"
#include "par.h"
#include <stdatomic.h>
#include <string.h>

typedef struct { uint64_t key; uint32_t pos; } item;
typedef struct {
    const uint8_t *x;
    uint32_t n, *sa, *start;            /* start: 65537 bucket bounds */
    uint32_t depth, run;                /* bytes to sort by, most positions sorted together */
    uint32_t (*count)[65536];
    unsigned parts, groups, *group;     /* group: bounds of runs of buckets of similar total size */
    const aer_allocator *al;
    atomic_llong budget;
    atomic_int fail;
} sorter;

/* 8 bytes from i on, zeros past the end; ties with real zeros are broken by length in less(). */
static inline uint64_t key_at(const sorter *s, uint32_t i) {
    uint64_t v = 0;
    if (i + 8 <= s->n) { memcpy(&v, s->x + i, 8); return __builtin_bswap64(v); }
    for (uint32_t k = 0; k < 8; k++) v = v << 8 | (i + k < s->n ? s->x[i + k] : 0);
    return v;
}
static inline void swap(item *a, item *b) { item t = *a; *a = *b; *b = t; }

static void sort_items(sorter *s, item *a, uint32_t n, uint32_t depth, long long *work);
/* a[0..n) share their first `depth` bytes including the current key. */
static void deeper(sorter *s, item *a, uint32_t n, uint32_t depth, long long *work) {
    if (n < 2 || atomic_load_explicit(&s->fail, memory_order_relaxed)) return;
    *work += n;
    if (*work > 1 << 16) {
        if (atomic_fetch_sub(&s->budget, *work) < *work) { atomic_store(&s->fail, 1); return; }
        *work = 0;
    }
    if (depth >= s->depth) {                            /* equal: by position, as they mostly still are */
        uint32_t i = 1;
        while (i < n && a[i].pos > a[i - 1].pos) i++;
        if (i == n) return;
        for (i = 0; i < n; i++) a[i].key = a[i].pos;
        sort_items(s, a, n, depth, work);
        return;
    }
    /* Suffixes that end within the shared bytes: shorter ones first. At most 8 per call, since their positions differ. */
    uint32_t m = 0;
    for (uint32_t i = 0; i < n; i++) if (a[i].pos + depth >= s->n) swap(&a[i], &a[m++]);
    for (uint32_t i = 1; i < m; i++) for (uint32_t j = i; j && a[j].pos > a[j - 1].pos; j--) swap(&a[j], &a[j - 1]);
    a += m;
    n -= m;
    for (uint32_t i = 0; i < n; i++) {
        if (i + 12 < n) __builtin_prefetch(s->x + a[i + 12].pos + depth);
        a[i].key = key_at(s, a[i].pos + depth);
    }
    sort_items(s, a, n, depth + 8, work);
}
static void heap_sort(item *a, uint32_t n) {
    for (uint32_t top = n / 2, end = n; end > 1;) {
        if (top) top--;
        else swap(&a[0], &a[--end]);
        for (uint32_t i = top, k; (k = 2 * i + 1) < end; i = k) {
            if (k + 1 < end && a[k + 1].key > a[k].key) k++;
            if (a[i].key >= a[k].key) break;
            swap(&a[i], &a[k]);
        }
    }
}
static void sort_items(sorter *s, item *a, uint32_t n, uint32_t depth, long long *work) {
    /* Content made to defeat the pivots must not make the time quadratic: a part that cuts badly too often is sorted another way. */
    for (int bad = 0; n > 16;) {
        if (bad > 8) { heap_sort(a, n); break; }
        uint64_t x = a[n / 8].key, y = a[n / 2].key, z = a[n - 1 - n / 8].key;
        uint64_t v = x < y ? (y < z ? y : x < z ? z : x) : (x < z ? x : y < z ? z : y);
        uint32_t lt = 0, gt = n;
        for (uint32_t i = 0; i < gt;) {
            if (a[i].key < v) swap(&a[i++], &a[lt++]);
            else if (a[i].key > v) swap(&a[i], &a[--gt]);
            else i++;
        }
        bad += lt > n - n / 16 || n - gt > n - n / 16;
        deeper(s, a + lt, gt - lt, depth, work);
        if (lt < n - gt) { sort_items(s, a, lt, depth, work); a += gt; n -= gt; }
        else { sort_items(s, a + gt, n - gt, depth, work); n = lt; }
    }
    if (n <= 16) for (uint32_t i = 1; i < n; i++) {
        item t = a[i];
        uint32_t j = i;
        for (; j && a[j - 1].key > t.key; j--) a[j] = a[j - 1];
        a[j] = t;
    }
    for (uint32_t i = 0; i < n;) {
        uint32_t j = i + 1;
        while (j < n && a[j].key == a[i].key) j++;
        deeper(s, a + i, j - i, depth, work);
        i = j;
    }
}

static inline unsigned pair(const sorter *s, uint32_t i) { return (unsigned)s->x[i] << 8 | (i + 1 < s->n ? s->x[i + 1] : 0); }
static void count_part(void *c, unsigned j, unsigned w) {
    sorter *s = c;
    (void)w;
    uint32_t from = (uint32_t)((uint64_t)s->n * j / s->parts), to = (uint32_t)((uint64_t)s->n * (j + 1) / s->parts), *k = s->count[j];
    memset(k, 0, sizeof s->count[j]);
    for (uint32_t i = from; i < to; i++) k[pair(s, i)]++;
}
static void place_part(void *c, unsigned j, unsigned w) {
    sorter *s = c;
    (void)w;
    uint32_t from = (uint32_t)((uint64_t)s->n * j / s->parts), to = (uint32_t)((uint64_t)s->n * (j + 1) / s->parts), *k = s->count[j];
    for (uint32_t i = from; i < to; i++) s->sa[k[pair(s, i)]++] = i;
}
static void sort_group(void *c, unsigned j, unsigned w) {
    (void)w;
    sorter *s = c;
    long long work = 0;
    uint32_t big = 1;
    for (unsigned b = s->group[j]; b < s->group[j + 1]; b++) if (s->start[b + 1] - s->start[b] > big) big = s->start[b + 1] - s->start[b];
    if (big > s->run) big = s->run;
    item *t = aer_alloc(s->al, big * sizeof *t);
    if (!t) { atomic_store(&s->fail, 1); return; }
    for (unsigned b = s->group[j]; b < s->group[j + 1]; b++) {
        for (uint32_t *p = s->sa + s->start[b], *end = s->sa + s->start[b + 1]; p < end;) {
            uint32_t n = end - p < s->run ? (uint32_t)(end - p) : s->run;
            for (uint32_t i = 0; i < n; i++) t[i].pos = p[i];
            deeper(s, t, n, 2, &work);
            for (uint32_t i = 0; i < n; i++) p[i] = t[i].pos;
            p += n;
        }
    }
    aer_dealloc(s->al, t);
    if (atomic_fetch_sub(&s->budget, work) < work) atomic_store(&s->fail, 1);
}

static int sort_by(const aer_allocator *al, int threads, uint32_t depth, uint32_t run, const uint8_t *x, uint32_t n, uint32_t *sa) {
    sorter s = {.x = x, .n = n, .sa = sa, .depth = depth, .run = run};
    if (threads < 1) threads = 1;
    if (threads > PAR_MAX) threads = PAR_MAX;
    s.parts = (unsigned)threads < n >> 18 ? (unsigned)threads : (n >> 18) + 1;
    s.count = aer_alloc(al, s.parts * sizeof *s.count);
    s.start = aer_alloc(al, 65537 * 2 * sizeof *s.start);
    int ok = 0;
    if (!s.count || !s.start) goto done;
    s.group = (unsigned *)(s.start + 65537);
    atomic_init(&s.budget, depth == UINT32_MAX ? (long long)n * 8 : INT64_MAX);
    atomic_init(&s.fail, 0);
    par_for(threads, s.parts, count_part, &s);
    uint32_t at = 0, big = 0;
    for (unsigned b = 0; b < 65536; b++) {
        s.start[b] = at;
        for (unsigned j = 0; j < s.parts; j++) { uint32_t k = s.count[j][b]; s.count[j][b] = at; at += k; }
        if (at - s.start[b] > big) big = at - s.start[b];
    }
    s.start[65536] = at;
    if (big > n / 8 && depth == UINT32_MAX) goto done;                          /* one bucket would keep one thread busy and the others waiting */
    par_for(threads, s.parts, place_part, &s);
    s.group[0] = 0;
    for (unsigned b = 0; b < 65536; b++)
        if (b == 65535 || s.start[b + 1] - s.start[s.group[s.groups]] > n / 512 + 64) s.group[++s.groups] = b + 1;
    s.al = al;
    par_for(threads, s.groups, sort_group, &s);
    ok = !atomic_load(&s.fail);
done:
    aer_dealloc(al, s.start);
    aer_dealloc(al, s.count);
    return ok;
}
int aer_suffix_sort(const aer_allocator *a, int threads, const uint8_t *x, uint32_t n, uint32_t *sa) { return sort_by(a, threads, UINT32_MAX, UINT32_MAX, x, n, sa); }
enum { RUN = 1 << 21 };
int aer_prefix_sort(const aer_allocator *a, int threads, uint32_t depth, const uint8_t *x, uint32_t n, uint32_t *sa) { return sort_by(a, threads, depth, RUN, x, n, sa); }
/* Buckets sorted at the same time hold at most n positions together. */
size_t aer_sort_memory(uint32_t n) {
    return ((size_t)n + PAR_MAX) * sizeof(item) + (PAR_MAX < (n >> 18) + 1 ? PAR_MAX : (n >> 18) + 1) * sizeof(uint32_t[65536]) + 65537 * 2 * sizeof(uint32_t);
}
size_t aer_prefix_sort_memory(uint32_t n, int threads) {
    size_t t = threads < 1 ? 1 : threads > PAR_MAX ? PAR_MAX : (size_t)threads, run = n < RUN ? n : RUN;
    return t * (run * sizeof(item) + sizeof(uint32_t[65536])) + 65537 * 2 * sizeof(uint32_t);
}
