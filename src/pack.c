#include "pack.h"
#include <pthread.h>
#include "bwt/bwt.h"
#include "lza/parse.h"
#include "par.h"
#include "words.h"

enum { R = LZA_MAX_RAW, GAP = 16, PIECES = 4, PIECE = 1 << 17 };
#ifndef BWT_SHARE
#define BWT_SHARE 40
#endif

/* ---- encoder ---- */
typedef struct {
    struct lza_parser *parser;
    void *model;
    nib_rec *rec;
    lza_tokens t;
} coder;
typedef struct {
    const aer_allocator *a;
    int threads, fresh, last, near, far, passes;
    const uint8_t *x;
    uint32_t n;
    const uint32_t *cut;                /* of coded text: block j is x[cut[j]..cut[j + 1]), block 0 the dictionary. NULL: blocks of R bytes */
    lza_index z;
    uint8_t *stage;                     /* block j is built at stage + j * (R + GAP) */
    size_t *size;                       /* of block j; 0: covered by the BWT block before it */
    coder *c;
} packer;

static int coder_new(coder *c, const aer_allocator *a) {
    *c = (coder){.model = aer_alloc(a, lza_model_size()), .rec = aer_alloc(a, LZA_RECS(R) * sizeof(nib_rec))};
    void *m = aer_alloc(a, lza_parser_memory(R));
    c->parser = m ? lza_parser_init(m, R) : NULL;
    c->t = (lza_tokens){.seq = aer_alloc(a, (R / 2 + 1) * sizeof(lza_seq)), .lit = aer_alloc(a, R + 1),
                        .cls = aer_alloc(a, 3 * (R / 2 + 1)), .info = aer_alloc(a, R + 1)};
    return c->model && c->rec && m && c->t.seq && c->t.lit && c->t.cls && c->t.info;
}
static void coder_free(coder *c, const aer_allocator *a) {
    aer_dealloc(a, c->t.info);
    aer_dealloc(a, c->t.cls);
    aer_dealloc(a, c->t.lit);
    aer_dealloc(a, c->t.seq);
    aer_dealloc(a, c->rec);
    aer_dealloc(a, c->model);
    aer_dealloc(a, c->parser);
}
static void tag(const packer *p, uint8_t *o, unsigned type, uint32_t at, uint32_t raw) {
    o[0] = (uint8_t)(type | (!at && p->fresh ? TAG_RESET : 0) | (p->last && at + raw == p->n ? TAG_LAST : 0));
}
/* The payload lies at o + GAP; puts the header before it and closes the gap. */
static size_t finish(const packer *p, uint8_t *o, unsigned type, uint32_t at, uint32_t raw, size_t z) {
    size_t h = 1 + aer_put_varint(o + 1, raw);
    if (z) h += aer_put_varint(o + h, z);
    if (!z || h + z > raw) {
        type = T_RAW;
        h = 1 + aer_put_varint(o + 1, raw);
        memcpy(o + h, p->x + at, z = raw);
    } else memmove(o + h, o + GAP, z);
    tag(p, o, type, at, raw);
    return h + z;
}
static void lza_job(void *v, unsigned j, unsigned w) {
    packer *p = v;
    if (p->size[j] != SIZE_MAX) return;
    coder *c = &p->c[w];
    uint32_t at = p->cut ? p->cut[j] : j * (uint32_t)R, raw = p->cut ? p->cut[j + 1] - at : p->n - at < R ? p->n - at : R;
    const uint8_t *x = p->x + at;
    uint8_t *o = p->stage + (size_t)j * (R + GAP);
    if (raw > 1 && !memcmp(x, x + 1, raw - 1)) {
        size_t h = 1 + aer_put_varint(o + 1, raw);
        o[h] = x[0];
        tag(p, o, T_RUN, at, raw);
        p->size[j] = h + 1;
        return;
    }
    size_t z = 0;
    if (raw >= 16) {
        lza_parse(c->parser, &p->z, at, raw, (unsigned)p->near, (unsigned)p->far, (unsigned)p->passes, &c->t);
        z = lza_write(&c->t, at, raw, c->model, c->rec, o + GAP, raw - 1);
    }
    p->size[j] = finish(p, o, p->cut && !j ? T_WORDS : T_LZA, at, raw, z);
}

/* 0: done, 1: does not shrink, 2: no memory. */
static uint8_t bwt_region(packer *p, uint32_t at, uint32_t raw, int strong, int threads) {
    uint8_t *o = p->stage + (size_t)(at / R) * (R + GAP);
    size_t z = aer_bwt_encode(p->a, threads, strong, p->x + at, raw, o + GAP, raw - 1);
    if (!z || z == SIZE_MAX) return z ? 2 : 1;
    for (uint32_t j = at / R; j < (at + raw + R - 1) / R; j++) p->size[j] = 0;
    p->size[at / R] = finish(p, o, T_BWT, at, raw, z);
    return 0;
}

typedef struct { packer *p; uint8_t *use, *failed; int strong, threads; } region_ctx;
static void region_job(void *v, unsigned j, unsigned w) {
    region_ctx *c = v;
    uint32_t at = j * (uint32_t)PACK_REGION, n = c->p->n;
    (void)w;
    if (c->use[j]) c->failed[j] = bwt_region(c->p, at, n - at < PACK_REGION ? n - at : PACK_REGION, c->strong, c->threads);
}

/* x[0..n) as one LZA block of its own at o + GAP: size, 0 if it does not shrink, SIZE_MAX without memory. */
static size_t lza_alone(const packer *q, const uint8_t *x, uint32_t n, uint8_t *o) {
    lza_index i;
    coder c = {0};
    size_t z = SIZE_MAX;
    if (lza_index_new(&i, q->a, 1, x, n) && coder_new(&c, q->a)) {
        i.history = !q->fresh;
        lza_parse(c.parser, &i, 0, n, (unsigned)q->near, (unsigned)q->far, (unsigned)q->passes, &c.t);
        z = lza_write(&c.t, 0, n, c.model, c.rec, o + GAP, n - 1);
    }
    coder_free(&c, q->a);
    lza_index_free(&i, q->a);
    return z;
}

/* Which coder suits a region: PIECES parts from all over it, coded both ways. Inputs of one block are coded whole, and the result stays. */
typedef struct { const packer *p; uint32_t len; unsigned pieces; size_t z[PACK_MAX / PACK_REGION * PIECES][2]; uint8_t *out[2]; } sampler;
static void sample_job(void *v, unsigned j, unsigned w) {
    sampler *s = v;
    const packer *q = s->p;
    const aer_allocator *a = q->a;
    (void)w;
    unsigned lza = j & 1, k = j / 2 % s->pieces;
    uint32_t at = j / 2 / s->pieces * (uint32_t)PACK_REGION, raw = q->n - at < PACK_REGION ? q->n - at : PACK_REGION, n = raw < s->len ? raw : s->len;
    const uint8_t *x = q->x + at + (uint32_t)((uint64_t)(raw - n) * (2 * k + 1) / (2 * s->pieces));
    size_t *z = &s->z[j / 2][lza];
    *z = SIZE_MAX;                                      /* no memory */
    uint8_t *o = aer_alloc(a, n + GAP);
    if (!o) return;
    if (!lza) *z = raw < BWT_MIN_RAW ? 0 : aer_bwt_encode(a, 1, 0, x, n, o + GAP, n - 1);
    else *z = lza_alone(q, x, n, o);
    if (q->n <= R) s->out[lza] = o;
    else aer_dealloc(a, o);
    if (!*z) *z = n;                                    /* does not shrink */
}

static pthread_once_t once = PTHREAD_ONCE_INIT;
/* All blocks that are not done yet. */
static int lza_stage(packer *p, uint32_t blocks) {
    unsigned workers = (unsigned)p->threads < blocks ? (unsigned)p->threads : blocks;
    p->c = aer_alloc(p->a, workers * sizeof *p->c);
    if (!p->c) return 0;
    memset(p->c, 0, workers * sizeof *p->c);
    int ok = lza_index_new(&p->z, p->a, p->threads, p->x, p->n);
    p->z.history = !p->fresh;
    for (unsigned w = 0; w < workers && ok; w++) ok = coder_new(&p->c[w], p->a);
    if (ok) par_for((int)workers, blocks, lza_job, p);
    for (unsigned w = 0; w < workers; w++) coder_free(&p->c[w], p->a);
    lza_index_free(&p->z, p->a);
    aer_dealloc(p->a, p->c);
    return ok;
}
static size_t gather(packer *p, uint32_t blocks) {
    size_t at = 0;
    for (uint32_t j = 0; j < blocks; j++) {
        memmove(p->stage + at, p->stage + (size_t)j * (R + GAP), p->size[j]);
        at += p->size[j];
    }
    return at;
}
/* The coded text as LZA blocks. Size, 0 if the dictionary does not shrink, SIZE_MAX without memory. */
static size_t pack_coded(const packer *q, const coded_text *t, uint8_t **out) {
    const aer_allocator *a = q->a;
    packer p = *q;
    size_t r = SIZE_MAX;
    p.x = t->y;
    p.n = t->n;
    p.cut = t->cut;
    p.stage = aer_alloc(a, t->blocks * (size_t)(R + GAP));
    p.size = aer_alloc(a, t->blocks * sizeof *p.size);
    *out = NULL;
    if (p.stage && p.size) {
        for (uint32_t j = 0; j < t->blocks; j++) p.size[j] = SIZE_MAX;
        if (lza_stage(&p, t->blocks)) r = (p.stage[0] & 7) == T_WORDS ? gather(&p, t->blocks) : 0;
    }
    aer_dealloc(a, p.size);
    if (r && r != SIZE_MAX) *out = p.stage;
    else aer_dealloc(a, p.stage);
    return r;
}
/* Whether coded text is smaller, from as many pieces as the plain text was judged by (their size: plain), each standing for as much text. */
typedef struct { const packer *p; uint32_t from, n, len, pieces; size_t z[PACK_MAX / PACK_REGION * PIECES]; } coded_sampler;
static void coded_job(void *v, unsigned j, unsigned w) {
    coded_sampler *s = v;
    const packer *q = s->p;
    uint8_t *o = aer_alloc(q->a, s->len + GAP);
    (void)w;
    s->z[j] = o ? lza_alone(q, q->x + s->from + (uint32_t)((uint64_t)(s->n - s->len) * (2 * j + 1) / (2 * s->pieces)), s->len, o) : SIZE_MAX;
    aer_dealloc(q->a, o);
}
static int prefer_words(const packer *q, const coded_text *t, size_t plain, uint32_t pieces) {
    packer p = *q;
    p.x = t->y;
    uint32_t from = t->cut[1], n = t->n - from;
    coded_sampler s = {.p = &p, .from = from, .n = n, .pieces = pieces, .len = (uint32_t)((uint64_t)n * PIECE / q->n)};
    if ((uint64_t)s.len * pieces > n) s.len = n / pieces;
    par_for(q->threads, pieces, coded_job, &s);
    uint64_t z = (uint64_t)from * 2 / 5 * s.len * pieces / n;       /* the dictionary shrinks to about that */
    for (uint32_t j = 0; j < pieces; j++) { if (s.z[j] == SIZE_MAX) return -1; z += s.z[j]; }
    return z < plain;
}

size_t aer_pack(const aer_allocator *a, int threads, int how, int first, int last, const uint8_t *x, uint32_t n, uint8_t **out) {
    uint32_t blocks = (n + R - 1) / R, regions = (n + PACK_REGION - 1) / PACK_REGION;
    size_t r = SIZE_MAX;
    coded_text text = {0};
    pthread_once(&once, lza_parse_init);
    threads = threads < 1 ? 1 : threads > PAR_MAX ? PAR_MAX : threads;
    packer p = {.a = a, .threads = threads, .fresh = first, .last = last, .x = x, .n = n};
    uint8_t use[PACK_MAX / PACK_REGION] = {0}, failed[PACK_MAX / PACK_REGION] = {0};
    p.near = how == PACK_FAST ? 2 : 8;
    p.far = how == PACK_FAST ? 4 : 32;
    p.passes = how == PACK_FAST ? 1 : 3;
    p.stage = aer_alloc(a, blocks * (size_t)(R + GAP));
    p.size = aer_alloc(a, blocks * sizeof *p.size);
    if (!p.stage || !p.size) goto done;
    for (uint32_t j = 0; j < blocks; j++) p.size[j] = SIZE_MAX;
    int words = how == PACK_FAST && first ? words_encode(a, threads, x, n, &text) : 0;
    if (words < 0) goto done;
    int dense = 0;                      /* BWT regions that shrink less than tenfold: sorting on all threads beats regions side by side (R47) */
    if (how == PACK_FAST && (n > R || (n >= 16 && memcmp(x, x + 1, n - 1)))) {
        int whole = n <= R, ok = 1;
        size_t part = 0, coded = 0, plain = 0;
        sampler s = {.p = &p, .len = whole ? R : PIECE, .pieces = whole ? 1 : PIECES};
        par_for(threads, regions * s.pieces * 2, sample_job, &s);
        for (uint32_t j = 0; j < regions; j++) {
            size_t z[2] = {0, 0};
            for (unsigned k = 0; k < s.pieces * 2; k++) {
                size_t m = s.z[j * s.pieces + k / 2][k & 1];
                if (m == SIZE_MAX) ok = 0;
                z[k & 1] += m;
            }
            /* BWT blocks gain more from length than the pieces show (R45), and cost decoding time per byte of content: each must save a share of it */
            size_t share = (whole ? n : s.pieces * (size_t)s.len) / BWT_SHARE;
            use[j] = z[0] + share < z[1] + (whole ? 0 : z[1] / 16);
            plain += use[j] ? z[0] - z[0] / 16 : z[1];
            if (use[j]) part += s.pieces * (size_t)s.len, coded += z[0];
        }
        dense = coded > part / 10;
        if (whole && ok) {
            size_t z = s.z[0][!use[0]];
            memcpy(p.stage, s.out[!use[0]], GAP + z);
            p.size[0] = finish(&p, p.stage, use[0] ? T_BWT : T_LZA, 0, n, z < n ? z : 0);
        }
        aer_dealloc(a, s.out[0]);
        aer_dealloc(a, s.out[1]);
        if (!ok) goto done;
        if (words && !whole && (words = prefer_words(&p, &text, plain, regions * PIECES)) < 0) goto done;
        if (words) {
            uint8_t *o;
            if (!whole) { aer_dealloc(a, p.stage); p.stage = NULL; }
            size_t z = pack_coded(&p, &text, &o);
            if (z == SIZE_MAX) goto done;
            if (z && (!whole || z < p.size[0])) {
                aer_dealloc(a, p.stage);
                p.stage = o;
                r = z;
                goto done;
            }
            aer_dealloc(a, o);
            if (!whole && !(p.stage = aer_alloc(a, blocks * (size_t)(R + GAP)))) goto done;
        }
        if (whole) { r = p.size[0]; goto done; }
    }
    unsigned bwt = 0;
    for (uint32_t j = 0; j < regions; j++) bwt += use[j] |= how == PACK_BWT;
    if (bwt) {
        int many = (unsigned)threads > 2 * bwt && dense ? 1 : threads < (int)bwt ? threads : (int)bwt;   
        region_ctx c = {&p, use, failed, how == PACK_BWT, (threads + many - 1) / many};
        par_for(many, regions, region_job, &c);
        for (uint32_t j = 0; j < regions; j++) {
            if (failed[j] > 1) goto done;
            bwt -= failed[j];
        }
        if (bwt < regions && how == PACK_BWT) { r = 0; goto done; }
    }
    if (bwt < regions && !lza_stage(&p, blocks)) goto done;
    r = gather(&p, blocks);
done:
    words_free(a, &text);
    aer_dealloc(a, p.size);
    if (r && r != SIZE_MAX) *out = p.stage;
    else aer_dealloc(a, p.stage);
    return r;
}

size_t aer_pack_memory(uint32_t n, int threads) {
    size_t t = threads < 1 ? 1 : threads > PAR_MAX ? PAR_MAX : (size_t)threads, blocks = (n + (size_t)R - 1) / R, regions = (n + (size_t)PACK_REGION - 1) / PACK_REGION;
    size_t one = sizeof(coder) + lza_model_size() + LZA_RECS(R) * sizeof(nib_rec) + lza_parser_memory(R) + (R / 2 + 1) * (sizeof(lza_seq) + 3) + 2 * (R + 1);
    size_t lza = lza_index_memory(n, threads) + (t < blocks ? t : blocks) * one;
    size_t bwt = aer_bwt_encode_memory(n < PACK_REGION ? n : PACK_REGION, threads) * (t < regions ? t : regions);
    size_t jobs = n <= R ? 2 : regions * PIECES * 2, part = n <= R ? n : PIECE, job = lza_index_memory((uint32_t)part, 1) + one, bwt1 = aer_bwt_encode_memory((uint32_t)part, 1);
    size_t sample = (t < jobs ? t : jobs) * (part + GAP + (job > bwt1 ? job : bwt1)) + (n <= R ? 2 * (part + GAP) : 0);
    size_t most = lza > bwt ? lza : bwt;
    size_t stage = blocks * ((size_t)R + GAP + sizeof(size_t)), words = words_encode_memory(n, threads), text = words_text_memory(n);
    if (words > text + most) most = words - text;
    if (most < sample) most = sample;
    return stage + (n <= R ? stage : 0) + (blocks / 4 + 3) * ((size_t)R + GAP + sizeof(size_t)) + text + most;
}

/* ---- decoder ---- */
typedef struct {
    lza_tokens t;
    uint8_t *in;
    aer_lza_job b;
    aer_status st;
    int done;                           /* the tokens are read; for coded text later: the text is expanded, over the tokens */
    const uint8_t *y;                   /* the block, once rebuilt */
    size_t text;
} slot;
typedef struct { aer_unpack *u; pthread_t id; uint8_t *model; } reader;
struct aer_unpack {
    aer_allocator a;
    unsigned workers, slots, up;        /* the caller is one of the workers; up: threads started */
    uint64_t taken, claimed, put;       /* blocks so far; they must not wrap: taken <= claimed <= put <= taken + slots */
    uint64_t built, opened;             /* coded text: blocks rebuilt, and of these claimed for expansion; at least taken when it matters */
    word_book *book;
    int stop;
    pthread_mutex_t lock;
    pthread_cond_t more, done;
    slot *s;
    uint8_t *model;                     /* of the caller */
    reader r[PAR_MAX];
};
enum { SEQ = (R / 2 + 1) * sizeof(lza_seq), LIT = R + 16, CLS = 3 * (R / 2 + 1), SLOT = SEQ + 2 * LIT + CLS + R };
_Static_assert(PAR_MAX >= 16, "worker_count");

static size_t unpack_memory(unsigned workers, unsigned slots) {
    return sizeof(aer_unpack) + sizeof(word_book) + slots * (sizeof(slot) + (size_t)SLOT) + workers * (lza_model_size() + 64);
}
static unsigned worker_count(int threads) { return threads < 1 ? 1 : threads > 16 ? 16 : (unsigned)threads; }
static unsigned slot_count(unsigned workers) { return workers > 1 ? workers + 2 : 1; }
size_t aer_unpack_memory(int threads) {
    unsigned w = worker_count(threads);
    return unpack_memory(w, slot_count(w));
}
void aer_unpack_free(aer_unpack *u) {
    if (!u) return;
    aer_allocator a = u->a;
    pthread_mutex_lock(&u->lock);
    u->stop = 1;
    pthread_cond_broadcast(&u->more);
    pthread_mutex_unlock(&u->lock);
    for (unsigned i = 0; i < u->up; i++) pthread_join(u->r[i].id, NULL);
    aer_dealloc(&a, u->book);
    if (u->s) for (unsigned i = 0; i < u->slots; i++) aer_dealloc(&a, u->s[i].t.seq);
    aer_dealloc(&a, u->s);
    aer_dealloc(&a, u->model);
    pthread_cond_destroy(&u->more);
    pthread_cond_destroy(&u->done);
    pthread_mutex_destroy(&u->lock);
    aer_dealloc(&a, u);
}
aer_unpack *aer_unpack_new(const aer_allocator *a, int threads, size_t room, size_t *used) {
    unsigned w = worker_count(threads);
    while (w > 1 && unpack_memory(w, slot_count(w)) > room) w--;
    *used = 0;
    if (unpack_memory(w, slot_count(w)) > room) return NULL;
    *used = unpack_memory(w, slot_count(w));
    aer_unpack *u = aer_alloc(a, sizeof *u);
    if (!u) return NULL;
    memset(u, 0, sizeof *u);
    u->a = *a;
    u->workers = w;
    u->slots = slot_count(w);
    pthread_mutex_init(&u->lock, NULL);
    pthread_cond_init(&u->more, NULL);
    pthread_cond_init(&u->done, NULL);
    size_t model = (lza_model_size() + 63) & ~(size_t)63;
    u->model = aer_alloc(a, w * model);
    u->s = aer_alloc(a, u->slots * sizeof *u->s);
    if (u->s) memset(u->s, 0, u->slots * sizeof *u->s);
    int ok = u->model && u->s;
    for (unsigned i = 0; ok && i + 1 < w; i++) u->r[i] = (reader){.u = u, .model = u->model + (i + 1) * model};
    for (unsigned i = 0; i < u->slots && ok; i++) {
        uint8_t *m = aer_alloc(a, SLOT);
        if (!m) ok = 0;
        else u->s[i].t = (lza_tokens){.seq = (lza_seq *)(void *)m, .lit = m + SEQ, .info = m + SEQ + LIT, .cls = m + SEQ + 2 * LIT}, u->s[i].in = m + SEQ + 2 * LIT + CLS;
    }
    if (ok) return u;
    aer_unpack_free(u);
    return NULL;
}

/* Reads the tokens of the first block nobody has claimed. Called and left with the lock held. */
static void read_next(aer_unpack *u, uint8_t *model) {
    slot *s = &u->s[u->claimed++ % u->slots];
    pthread_mutex_unlock(&u->lock);
    aer_status st = lza_read(&s->t, (uint32_t)s->b.at, s->b.raw, model, s->in, s->b.len);
    pthread_mutex_lock(&u->lock);
    s->st = st;
    s->done = 1;
    pthread_cond_signal(&u->done);
}
/* Expands the first block of coded text nobody has claimed, into the memory of its tokens. Lock as above. */
_Static_assert((R / 2 + 1) * sizeof(lza_seq) >= WORDS_TEXT + 64, "text over tokens");
static void open_next(aer_unpack *u) {
    slot *s = &u->s[u->opened++ % u->slots];
    pthread_mutex_unlock(&u->lock);
    size_t n = s->st ? 0 : words_expand(u->book, s->y, s->b.raw, (uint8_t *)s->t.seq);
    pthread_mutex_lock(&u->lock);
    if (n == SIZE_MAX) s->st = AER_E_CORRUPT, n = 0;
    s->text = n;
    s->done = 2;
    pthread_cond_signal(&u->done);
}
static void *reader_run(void *v) {
    reader *r = v;
    aer_unpack *u = r->u;
    pthread_mutex_lock(&u->lock);
    while (!u->stop)
        if (u->opened < u->built) open_next(u);
        else if (u->claimed != u->put) read_next(u, r->model);
        else pthread_cond_wait(&u->more, &u->lock);
    pthread_mutex_unlock(&u->lock);
    return NULL;
}
uint8_t *aer_unpack_slot(aer_unpack *u) { return u->put - u->taken < u->slots ? u->s[u->put % u->slots].in : NULL; }
void aer_unpack_put(aer_unpack *u, const aer_lza_job *b) {
    slot *s = &u->s[u->put % u->slots];
    s->b = *b;
    s->done = 0;
    pthread_mutex_lock(&u->lock);
    u->put++;
    pthread_cond_signal(&u->more);
    pthread_mutex_unlock(&u->lock);
    /* A block alone is left to the caller. Without threads the caller reads them all. */
    if (u->up + 1 < u->workers && u->up + 1 < u->put - u->taken && !pthread_create(&u->r[u->up].id, NULL, reader_run, &u->r[u->up])) u->up++;
}
const aer_lza_job *aer_unpack_next(const aer_unpack *u) { return &u->s[u->taken % u->slots].b; }
aer_status aer_unpack_take(aer_unpack *u, uint8_t *base, size_t origin, size_t window, size_t start) {
    slot *s = &u->s[u->taken % u->slots];
    pthread_mutex_lock(&u->lock);
    while (!s->done)
        if (u->claimed != u->put) read_next(u, u->model);
        else pthread_cond_wait(&u->done, &u->lock);
    pthread_mutex_unlock(&u->lock);
    size_t lo = start > window ? start - window : 0;
    if (s->b.reset) lo = start;
    else if (origin > lo) lo = origin;
    aer_status st = s->st ? s->st : lza_copy(&s->t, base, (uint32_t)lo, (uint32_t)start, s->b.raw);
    u->taken++;                         /* only the caller reads and writes it */
    return st;
}

void aer_unpack_drop(aer_unpack *u) { u->taken++; }
static aer_status open_book(aer_unpack *u, const uint8_t *d, size_t n) {
    if (!u->book && !(u->book = aer_alloc(&u->a, sizeof *u->book))) return AER_E_NOMEM;
    return words_open(u->book, d, n) ? AER_OK : AER_E_CORRUPT;
}
aer_status aer_unpack_text(aer_unpack *u, uint8_t *base, const uint8_t **x, size_t *n) {
    slot *want = &u->s[u->taken % u->slots];
    pthread_mutex_lock(&u->lock);
    if (u->built < u->taken) u->built = u->opened = u->taken;           /* plain blocks or none since the last coded one */
    while (want->done < 2) {
        slot *s = &u->s[u->built % u->slots];
        if (u->built != u->put && s->done == 1) {                       /* rebuild in order, as far as the tokens are read */
            pthread_mutex_unlock(&u->lock);
            aer_status st = s->st ? s->st : lza_copy(&s->t, base, 0, (uint32_t)s->b.at, s->b.raw);
            s->y = base + s->b.at;
            if (s->b.kind == JOB_BOOK && !st) st = open_book(u, s->y, s->b.raw);
            pthread_mutex_lock(&u->lock);
            s->st = st;
            if (s->b.kind == JOB_BOOK) s->done = 2, s->text = 0, u->opened++;   /* always the oldest block, so nothing is waiting to be expanded */
            u->built++;
            if (u->opened < u->built) pthread_cond_signal(&u->more);
        } else if (u->opened < u->built) open_next(u);
        else if (u->claimed != u->put) read_next(u, u->model);
        else pthread_cond_wait(&u->done, &u->lock);
    }
    pthread_mutex_unlock(&u->lock);
    *x = (const uint8_t *)want->t.seq;
    *n = want->text;
    return want->st;
}
aer_status aer_unpack_expand(aer_unpack *u, const uint8_t *y, size_t n, const uint8_t **x, size_t *len) {
    uint8_t *o = (uint8_t *)u->s[0].t.seq;
    *len = words_expand(u->book, y, n, o);
    *x = o;
    return *len == SIZE_MAX ? AER_E_CORRUPT : AER_OK;
}
