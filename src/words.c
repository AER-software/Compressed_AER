#include "words.h"
#include "lza/lza.h"
#include "par.h"

enum { OTHER, LETTER, CODE, CAPITAL, ESCAPE };
static inline int letter(uint8_t c) { return (uint8_t)((c | 32) - 'a') < 26 || c > 127; }

/* ---- decoder ---- */
int words_open(word_book *b, const uint8_t *d, size_t n) {
    if (n < 2 || d[0] < 3 || n < 2 + (size_t)d[0]) return 0;
    uint32_t k = d[0], wide = k - 2, one = d[1];
    if (one > wide) return 0;
    for (int c = 0; c < 256; c++) b->kind[c] = letter((uint8_t)c) ? LETTER : OTHER;
    for (uint32_t i = 0; i < k; i++) {
        uint8_t c = d[2 + i];
        if (i && c <= d[1 + i]) return 0;
        b->kind[c] = i > 1 ? CODE : i ? CAPITAL : ESCAPE;
        b->index[c] = (uint8_t)(i - 2);
    }
    b->one = one;
    b->wide = wide;
    b->count = 0;
    const uint8_t *p = d + 2 + k, *end = d + n;
    uint32_t most = one + (wide - one) * wide;
    while (p < end) {
        uint32_t l = 0;
        word_slot *s = &b->slot[b->count];
        if (b->count == most) return 0;
        memset(s, 0, sizeof *s);
        while (p < end && *p != '\n' && l <= WORD_MAX) s->w[l++] = *p++;
        if (p == end || !l || l > WORD_MAX) return 0;
        p++;
        s->w[l] = ' ';
        b->len[b->count++] = (uint8_t)l;
    }
    return 1;
}
size_t words_expand(const word_book *b, const uint8_t *y, size_t n, uint8_t *out) {
    const uint8_t *end = y + n;
    uint8_t *p = out, *stop = out + WORDS_TEXT, flip = 0;
    uint32_t coded = 0, lit = 0;                        /* the last item was a code, whose space is written already; or a letter */
    while (y < end) {
        uint8_t c = *y++;
        uint32_t k = b->kind[c];
        if (p > stop) return SIZE_MAX;
        if (k > LETTER) {
            if (k == CODE) {
                uint32_t e = b->index[c];
                if (e >= b->one) {
                    if (y == end || b->kind[*y] != CODE) return SIZE_MAX;
                    e = b->one + (e - b->one) * b->wide + b->index[*y++];
                }
                if (e >= b->count) return SIZE_MAX;
                uint32_t l = b->len[e];
                const uint8_t *w = b->slot[e].w;
                *p = ' ';
                p += lit;
                memcpy(p, w, 16);
                if (l > 15) memcpy(p + 16, w + 16, 32);
                *p ^= flip;
                p += l + 1;
                flip = 0;
                coded = 1;
                lit = 0;
                continue;
            }
            if (flip || y == end) return SIZE_MAX;      /* a capital needs a code, an escape a byte */
            if (k == CAPITAL) { flip = 32; continue; }
            c = *y++;
            k = letter(c);
        }
        if (flip) return SIZE_MAX;
        p -= coded & (k ^ 1);
        *p++ = c;
        coded = 0;
        lit = k;
    }
    if (flip) return SIZE_MAX;
    p -= coded;
    return p > stop ? SIZE_MAX : (size_t)(p - out);
}

/* ---- encoder ---- */
enum { PART = 1 << 21, SEEN_LOG = 18, SEEN = 1 << SEEN_LOG, KEEP = 1 << 14, LEAST = 3, MARK = 1 << 12, BOOK_LOG = 18 };
typedef struct { uint64_t hash; uint32_t at, count; uint8_t len, cap; } word;
typedef struct { uint32_t y, x; } mark;             /* a place where a block may end: coded offset and text behind it */
typedef struct {
    uint32_t from, to, words, n, marks, freq[256];
    word *list;                                     /* KEEP words of this part */
    uint8_t *y;
    mark *mark;
} text_part;
typedef struct {
    const uint8_t *x;
    uint32_t n, one, wide, count;
    text_part *part;
    word **seen;                                    /* per worker */
    word *dict;
    uint32_t *book;                                 /* hash table of the dictionary: 1 + index */
    uint8_t kind[256], code[256];                   /* kind: CODE for every value taken from the text; code: the values in order */
} text;

static inline uint32_t scan(const uint8_t *x, uint32_t n, uint64_t *hash, int *cap) {
    uint64_t h = x[0] | 32u;
    uint32_t k = 1, large = 0;
    for (; k < n && letter(x[k]); k++) h = (h ^ x[k]) * UINT64_C(0x9E3779B97F4A7C15), h ^= h >> 29, large |= (uint8_t)(x[k] - 'A') < 26;
    *cap = k > 1 && !large && (uint8_t)(x[0] - 'A') < 26;
    if (!*cap) h ^= x[0] * UINT64_C(0xD6E8FEB86659FD93), h ^= h >> 32;
    else h ^= (x[0] | 32u) * UINT64_C(0xD6E8FEB86659FD93), h ^= h >> 32;
    *hash = h ^ k;
    return k;
}
static int by_hash(const void *a, const void *b) { const word *p = a, *q = b; return p->hash != q->hash ? (p->hash < q->hash ? -1 : 1) : (p->at > q->at) - (p->at < q->at); }
static int by_gain(const void *a, const void *b) {
    const word *p = a, *q = b;
    uint64_t x = (uint64_t)p->count * p->len, y = (uint64_t)q->count * q->len;
    return x != y ? (x < y ? 1 : -1) : by_hash(a, b);
}
static int by_count(const void *a, const void *b) { const word *p = a, *q = b; return p->count != q->count ? (p->count < q->count ? 1 : -1) : by_hash(a, b); }

static void count_job(void *v, unsigned j, unsigned w) {
    text *t = v;
    text_part *p = &t->part[j];
    word *seen = t->seen[w];
    const uint8_t *x = t->x;
    uint32_t used = 0;
    memset(seen, 0, SEEN * sizeof *seen);
    memset(p->freq, 0, sizeof p->freq);
    for (uint32_t i = p->from; i < p->to; i++) p->freq[x[i]]++;
    for (uint32_t i = p->from; i < p->to;) {
        if (!letter(x[i])) { i++; continue; }
        uint64_t h;
        int cap;
        uint32_t l = scan(x + i, p->to - i, &h, &cap);
        if (l > 1 && l <= WORD_MAX) {
            uint32_t s = (uint32_t)(h >> 20) & (SEEN - 1);
            while (seen[s].count && seen[s].hash != h) s = (s + 1) & (SEEN - 1);
            if (seen[s].count) seen[s].count++;
            else if (used < SEEN / 4 * 3) used++, seen[s] = (word){h, i, 1, (uint8_t)l, (uint8_t)cap};
        }
        i += l;
    }
    uint32_t k = 0;
    for (uint32_t s = 0; s < SEEN; s++) if (seen[s].count >= LEAST) seen[k++] = seen[s];
    qsort(seen, k, sizeof *seen, by_gain);
    p->words = k < KEEP ? k : KEEP;
    memcpy(p->list, seen, p->words * sizeof *seen);
}
static int same(const text *t, const word *d, const uint8_t *x, uint32_t l, int cap) {
    return d->len == l && !memcmp(t->x + d->at + 1, x + 1, l - 1) && (d->cap ? t->x[d->at] | 32 : t->x[d->at]) == (cap ? x[0] | 32 : x[0]);
}
static uint32_t look(const text *t, const uint8_t *x, uint32_t l, uint64_t h, int cap) {
    if (l < 2 || l > WORD_MAX) return 0;
    for (uint32_t s = (uint32_t)(h >> 20) & ((1u << BOOK_LOG) - 1); t->book[s]; s = (s + 1) & ((1u << BOOK_LOG) - 1)) {
        const word *d = &t->dict[t->book[s] - 1];
        if (d->hash == h && same(t, d, x, l, cap)) return t->book[s];
    }
    return 0;
}
/* A part begins after a byte that is no letter, so its codes do not depend on the part before it. */
static void code_job(void *v, unsigned j, unsigned w) {
    text *t = v;
    text_part *p = &t->part[j];
    const uint8_t *x = t->x, *code = t->code + 2, *kind = t->kind;
    uint8_t esc = t->code[0], capital = t->code[1], *y = p->y, *o = y;
    uint32_t one = t->one, wide = t->wide, at = 0;
    (void)w;
    p->marks = 0;
    for (uint32_t i = p->from; i < p->to;) {
        uint8_t c = x[i];
        if (!letter(c)) {
            if (kind[c]) *o++ = esc;
            *o++ = c;
            i++;
            if ((uint32_t)(o - y) - at >= MARK) p->mark[p->marks++] = (mark){at = (uint32_t)(o - y), i};
            continue;
        }
        uint64_t h;
        int cap;
        uint32_t l = scan(x + i, p->to - i, &h, &cap), e = look(t, x + i, l, h, cap);
        for (;;) {                                      /* words with one space between them */
            int was = e != 0;
            if (e) {
                if (cap) *o++ = capital;
                if (--e < one) *o++ = code[e];
                else *o++ = code[one + (e - one) / wide], *o++ = code[(e - one) % wide];
            } else for (uint32_t k = 0; k < l; k++) { if (kind[x[i + k]]) *o++ = esc; *o++ = x[i + k]; }
            i += l;
            if (p->to - i < 2 || x[i] != ' ' || !letter(x[i + 1])) break;
            l = scan(x + i + 1, p->to - i - 1, &h, &cap);
            e = look(t, x + i + 1, l, h, cap);
            if (!was && !e) break;
            i++;
        }
    }
    p->n = (uint32_t)(o - y);
}
static uint32_t part_count(uint32_t n) { return (n + PART - 1) / PART; }
static size_t part_room(uint32_t n) { return 2 * (size_t)n + 64; }

int words_encode(const aer_allocator *a, int threads, const uint8_t *x, uint32_t n, coded_text *out) {
    *out = (coded_text){0};
    if (n < 1 << 15) return 0;
    uint32_t parts = part_count(n), r = 0, m = 0;
    int res = -1, workers = threads < 1 ? 1 : (uint32_t)threads < parts ? threads : (int)parts;
    if (workers > PAR_MAX) workers = PAR_MAX;
    text t = {.x = x, .n = n};
    word *seen[PAR_MAX] = {0};
    mark *all = NULL;
    t.seen = seen;
    t.part = aer_alloc(a, parts * sizeof *t.part);
    word *lists = aer_alloc(a, (size_t)parts * KEEP * sizeof *lists);
    int ok = t.part && lists;
    if (t.part) memset(t.part, 0, parts * sizeof *t.part);
    for (int i = 0; i < workers && ok; i++) ok = (seen[i] = aer_alloc(a, SEEN * sizeof(word))) != NULL;
    if (!ok) goto done;
    for (uint32_t j = 0, at = 0; at < n; j++) {
        uint32_t end = n - at > PART + PART / 2 ? at + PART : n;
        while (end < n && end - at < PART + PART / 2 && letter(x[end - 1])) end++;
        if (end < n && letter(x[end - 1])) { res = 0; goto done; }              /* no text */
        t.part[j] = (text_part){.from = at, .to = end, .list = lists + (size_t)j * KEEP};
        at = end;
        r = j + 1;
    }
    par_for(workers, r, count_job, &t);
    for (int i = 0; i < workers; i++) aer_dealloc(a, seen[i]), seen[i] = NULL;
    /* values that become codes: those the text uses least */
    uint32_t freq[256] = {0}, k = 0;
    for (uint32_t j = 0; j < r; j++) for (int c = 0; c < 256; c++) freq[c] += t.part[j].freq[c];
    for (int c = 0; c < 256; c++) if (freq[c] <= n / 3000 && k < 255) t.code[k++] = (uint8_t)c, t.kind[c] = CODE;
    if (k < 32) { res = 0; goto done; }
    /* the same word in several parts */
    for (uint32_t j = 0; j < r; j++) { memmove(lists + m, t.part[j].list, t.part[j].words * sizeof *lists); m += t.part[j].words; }
    qsort(lists, m, sizeof *lists, by_hash);
    uint32_t u = 0;
    for (uint32_t i = 0; i < m; i++) {
        if (u && lists[u - 1].hash == lists[i].hash) lists[u - 1].count += lists[i].count;
        else lists[u++] = lists[i];
    }
    m = 0;
    for (uint32_t i = 0; i < u; i++) if (lists[i].count > 5 && (uint64_t)(lists[i].count - 1) * (lists[i].len - 1u) > lists[i].len + 8u) lists[m++] = lists[i];
    t.wide = k - 2;
    t.one = t.wide / 2;
    uint32_t most = t.one + (t.wide - t.one) * t.wide;
    if (most > WORDS_MAX) most = WORDS_MAX;
    qsort(lists, m, sizeof *lists, by_gain);
    if (m > most) m = most;
    qsort(lists, m, sizeof *lists, by_count);
    /* The dictionary must fit in a block, and the codes must save a good part of the text. */
    uint64_t saved = 0, letters = 2 + k;
    for (uint32_t i = 0; i < m; i++) {
        letters += lists[i].len + 1u;
        if (letters > LZA_MAX_RAW) { letters -= lists[i].len + 1u; m = i; break; }
        saved += (uint64_t)lists[i].count * (lists[i].len - (i < t.one ? 0u : 1u));
    }
    if (saved < letters + n / 6) { res = 0; goto done; }
    t.dict = lists;
    t.count = m;
    t.book = aer_alloc(a, sizeof(uint32_t) << BOOK_LOG);
    all = aer_alloc(a, sizeof(mark) * (2 * (size_t)n / MARK + r + 1));
    out->y = aer_alloc(a, part_room(n) + (size_t)letters);
    out->cut = aer_alloc(a, sizeof(uint32_t) * (2 * (size_t)n / MARK + r + 3));
    if (!t.book || !all || !out->y || !out->cut) goto done;
    memset(t.book, 0, sizeof(uint32_t) << BOOK_LOG);
    uint8_t *o = out->y;
    *o++ = (uint8_t)k;
    *o++ = (uint8_t)t.one;
    memcpy(o, t.code, k);
    o += k;
    for (uint32_t i = 0; i < m; i++) {
        const word *d = &lists[i];
        uint32_t s = (uint32_t)(d->hash >> 20) & ((1u << BOOK_LOG) - 1);
        while (t.book[s]) s = (s + 1) & ((1u << BOOK_LOG) - 1);
        t.book[s] = i + 1;
        memcpy(o, x + d->at, d->len);
        if (d->cap) o[0] |= 32;
        o += d->len;
        *o++ = '\n';
    }
    uint8_t *base = o;
    for (uint32_t j = 0; j < r; j++) {
        t.part[j].y = base + 2 * (size_t)t.part[j].from;
        t.part[j].mark = all + 2 * (size_t)t.part[j].from / MARK + j;
    }
    par_for(workers, r, code_job, &t);
    /* close the gaps and cut into blocks */
    uint32_t b = 0, last = 0, lasty = (uint32_t)(base - out->y), prev = 0, prevy = lasty;
    out->cut[b++] = 0;
    out->cut[b++] = lasty;
    for (uint32_t j = 0; j < r; j++) {
        const text_part *p = &t.part[j];
        uint32_t y0 = (uint32_t)(o - out->y);
        memmove(o, p->y, p->n);
        o += p->n;
        for (uint32_t i = 0; i <= p->marks; i++) {
            mark q = i < p->marks ? (mark){y0 + p->mark[i].y, p->mark[i].x} : (mark){y0 + p->n, p->to};
            if (q.y - lasty > LZA_MAX_RAW || q.x - last > WORDS_TEXT) {
                if (prevy == lasty) { res = 0; goto done; }
                out->cut[b++] = lasty = prevy;
                last = prev;
                if (q.y - lasty > LZA_MAX_RAW || q.x - last > WORDS_TEXT) { res = 0; goto done; }
            }
            prev = q.x;
            prevy = q.y;
        }
    }
    out->n = (uint32_t)(o - out->y);
    out->cut[b] = out->n;
    out->blocks = b;
    res = out->n < n / 8 * 7;
    if (res) {                                          /* only what is used stays */
        uint8_t *y = aer_alloc(a, out->n);
        uint32_t *cut = aer_alloc(a, (b + 1) * sizeof *cut);
        if (y) memcpy(y, out->y, out->n);
        if (cut) memcpy(cut, out->cut, (b + 1) * sizeof *cut);
        if (!y || !cut) res = -1;
        aer_dealloc(a, out->y);
        aer_dealloc(a, out->cut);
        out->y = y;
        out->cut = cut;
    }
done:
    for (int i = 0; i < workers; i++) aer_dealloc(a, seen[i]);
    aer_dealloc(a, t.book);
    aer_dealloc(a, all);
    aer_dealloc(a, lists);
    aer_dealloc(a, t.part);
    if (res != 1) words_free(a, out);
    return res;
}
void words_free(const aer_allocator *a, coded_text *t) {
    aer_dealloc(a, t->y);
    aer_dealloc(a, t->cut);
    *t = (coded_text){0};
}
/* What words_encode leaves allocated. */
size_t words_text_memory(uint32_t n) { return n / 8 * 7 + (2 * (size_t)n / MARK + part_count(n) + 3) * sizeof(uint32_t); }
size_t words_encode_memory(uint32_t n, int threads) {
    size_t parts = part_count(n), t = threads < 1 ? 1 : (size_t)threads < parts ? (size_t)threads : parts;
    size_t lists = parts * (KEEP * sizeof(word) + sizeof(text_part)), marks = 2 * (size_t)n / MARK + parts + 3;
    size_t count = t * SEEN * sizeof(word), code = (sizeof(uint32_t) << BOOK_LOG) + marks * (sizeof(mark) + sizeof(uint32_t)) + part_room(n) + LZA_MAX_RAW;
    return lists + (count > code ? count : code) + words_text_memory(n);
}
