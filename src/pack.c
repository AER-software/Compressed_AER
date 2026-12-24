#include "pack.h"
#include <pthread.h>
#include "bwt/bwt.h"
#include "lza/parse.h"
#include "par.h"

enum { R = LZA_MAX_RAW, GAP = 16, SAMPLE = 1 << 19 };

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
    uint32_t n, *first, *latest;        /* per index range */
    unsigned ranges;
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
static void index_job(void *v, unsigned j, unsigned w) {
    packer *p = v;
    (void)w;
    lza_index_range(&p->z, (uint32_t)((uint64_t)p->n * j / p->ranges), (uint32_t)((uint64_t)p->n * (j + 1) / p->ranges),
                    p->first + ((size_t)j << p->z.log), p->latest + ((size_t)j << p->z.log));
}
static int make_index(packer *p) {
    unsigned log = 14;
    while (log < 21 && (1u << log) < p->n / 4) log++;
    p->ranges = (unsigned)p->threads;
    p->z = (lza_index){p->x, p->n, log, aer_alloc(p->a, (size_t)p->n * 4 + 4)};
    size_t row = (size_t)4 << log;
    uint32_t *head = aer_alloc(p->a, row);
    p->first = aer_alloc(p->a, row * p->ranges);
    p->latest = aer_alloc(p->a, row * p->ranges);
    int ok = p->z.far && head && p->first && p->latest;
    if (ok) {
        memset(head, 255, row);
        par_for(p->threads, p->ranges, index_job, p);
        for (unsigned j = 0; j < p->ranges; j++) lza_index_join(&p->z, head, p->first + ((size_t)j << log), p->latest + ((size_t)j << log));
    }
    aer_dealloc(p->a, p->latest);
    aer_dealloc(p->a, p->first);
    aer_dealloc(p->a, head);
    return ok;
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
    uint32_t at = j * (uint32_t)R, raw = p->n - at < R ? p->n - at : R;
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
    p->size[j] = finish(p, o, T_LZA, at, raw, z);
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

/* A sample of the region, coded both ways. */
typedef struct { const aer_allocator *a; const uint8_t *x; uint32_t n; unsigned regions; uint8_t *use; } sampler;
static void sample_job(void *v, unsigned j, unsigned w) {
    sampler *s = v;
    (void)w;
    uint32_t at = j * (uint32_t)PACK_REGION, raw = s->n - at < PACK_REGION ? s->n - at : PACK_REGION, k = raw < SAMPLE ? raw : SAMPLE;
    s->use[j] = 2;                                      /* no memory */
    if (raw < BWT_MIN_RAW) { s->use[j] = 0; return; }
    const uint8_t *x = s->x + at + (raw - k) / 2;
    uint8_t *o = aer_alloc(s->a, k);
    size_t b = o ? aer_bwt_encode(s->a, 1, 0, x, k, o, k - 1) : SIZE_MAX;
    packer p = {.a = s->a, .threads = 1, .x = x, .n = k, .near = 2, .far = 1, .passes = 1};
    coder c = {0};
    if (!b) s->use[j] = 0;
    else if (b != SIZE_MAX && make_index(&p) && coder_new(&c, s->a)) {
        lza_parse(c.parser, &p.z, 0, k, 2, 1, 1, &c.t);
        size_t z = lza_write(&c.t, 0, k, c.model, c.rec, o, k - 1);
        s->use[j] = !z || b < z - z / 32;
    }
    coder_free(&c, s->a);
    aer_dealloc(s->a, p.z.far);
    aer_dealloc(s->a, o);
}

static pthread_once_t once = PTHREAD_ONCE_INIT;
size_t aer_pack(const aer_allocator *a, int threads, int how, int first, int last, const uint8_t *x, uint32_t n, uint8_t **out) {
    uint32_t blocks = (n + R - 1) / R, regions = (n + PACK_REGION - 1) / PACK_REGION;
    size_t r = SIZE_MAX, at = 0;
    pthread_once(&once, lza_parse_init);
    threads = threads < 1 ? 1 : threads > PAR_MAX ? PAR_MAX : threads;
    packer p = {.a = a, .threads = threads, .fresh = first, .last = last, .x = x, .n = n};
    unsigned workers = (unsigned)threads < blocks ? (unsigned)threads : blocks, lza = 0;
    uint8_t use[PACK_MAX / PACK_REGION] = {0}, failed[PACK_MAX / PACK_REGION] = {0};
    p.near = how == PACK_FAST ? 2 : 48;
    p.far = how == PACK_FAST ? 1 : 8;
    p.passes = how == PACK_FAST ? 1 : 2;
    p.stage = aer_alloc(a, blocks * (size_t)(R + GAP));
    p.size = aer_alloc(a, blocks * sizeof *p.size);
    if (!p.stage || !p.size) goto done;
    for (uint32_t j = 0; j < blocks; j++) p.size[j] = SIZE_MAX;
    if (how == PACK_FAST) {
        sampler s = {a, x, n, regions, use};
        par_for(threads, regions, sample_job, &s);
        for (uint32_t j = 0; j < regions; j++) if (use[j] > 1) goto done;
    }
    unsigned bwt = 0;
    for (uint32_t j = 0; j < regions; j++) bwt += use[j] |= how == PACK_BWT;
    if (bwt) {
        region_ctx c = {&p, use, failed, how == PACK_BWT, (int)(((unsigned)threads + bwt - 1) / bwt)};
        par_for(threads < (int)bwt ? threads : (int)bwt, regions, region_job, &c);
        for (uint32_t j = 0; j < regions; j++) {
            if (failed[j] > 1) goto done;
            bwt -= failed[j];
        }
        if (bwt < regions && how == PACK_BWT) { r = 0; goto done; }
    }
    lza = regions - bwt;
    if (lza) {
        p.c = aer_alloc(a, workers * sizeof *p.c);
        if (!p.c) goto done;
        memset(p.c, 0, workers * sizeof *p.c);
        int ok = make_index(&p);
        for (unsigned w = 0; w < workers && ok; w++) ok = coder_new(&p.c[w], a);
        if (ok) par_for((int)workers, blocks, lza_job, &p);
        for (unsigned w = 0; w < workers; w++) coder_free(&p.c[w], a);
        if (!ok) goto done;
    }
    for (uint32_t j = 0; j < blocks; j++) {
        memmove(p.stage + at, p.stage + (size_t)j * (R + GAP), p.size[j]);
        at += p.size[j];
    }
    r = at;
done:
    aer_dealloc(a, p.z.far);
    aer_dealloc(a, p.c);
    aer_dealloc(a, p.size);
    if (r && r != SIZE_MAX) *out = p.stage;
    else aer_dealloc(a, p.stage);
    return r;
}

size_t aer_pack_memory(uint32_t n, int threads) {
    size_t t = threads < 1 ? 1 : threads > PAR_MAX ? PAR_MAX : (size_t)threads, blocks = (n + (size_t)R - 1) / R, regions = (n + (size_t)PACK_REGION - 1) / PACK_REGION;
    size_t one = sizeof(coder) + lza_model_size() + LZA_RECS(R) * sizeof(nib_rec) + lza_parser_memory(R) + (R / 2 + 1) * (sizeof(lza_seq) + 3) + 2 * (R + 1);
    size_t lza = (size_t)n * 4 + 4 + ((size_t)4 << 21) * (2 * t + 1) + (t < blocks ? t : blocks) * one;
    size_t bwt = aer_bwt_encode_memory(n < PACK_REGION ? n : PACK_REGION, threads) * (t < regions ? t : regions);
    size_t sample = (t < regions ? t : regions) * (aer_bwt_encode_memory(SAMPLE, 1) + (size_t)SAMPLE * 5 + 4 + ((size_t)4 << 17) * 3 + one);
    size_t most = lza > bwt ? lza : bwt;
    return blocks * ((size_t)R + GAP + sizeof(size_t)) + (most > sample ? most : sample);
}

/* ---- decoder ---- */
typedef struct { lza_tokens t; uint8_t *in; aer_lza_job b; aer_status st; int done; } slot;
typedef struct { aer_unpack *u; pthread_t id; uint8_t *model; } reader;
struct aer_unpack {
    aer_allocator a;
    unsigned workers, slots, up;        /* the caller is one of the workers; up: threads started */
    unsigned taken, claimed, put;       /* blocks so far: taken <= claimed <= put <= taken + slots */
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
    return sizeof(aer_unpack) + slots * (sizeof(slot) + (size_t)SLOT) + workers * (lza_model_size() + 64);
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
static void *reader_run(void *v) {
    reader *r = v;
    aer_unpack *u = r->u;
    pthread_mutex_lock(&u->lock);
    while (!u->stop)
        if (u->claimed != u->put) read_next(u, r->model);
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
