/* Frame layer: header, blocks, checksum, streaming. Format: FORMAT.md sections 1, 2, 5. */
#include <stdlib.h>
#include <string.h>
#include "internal.h"
#include "bwt/bwt.h"
#include "entropy/cm.h"
#include "lza/lza.h"
#include "pack.h"
#define XXH_INLINE_ALL
#include "xxhash.h"

#define BLOCK_LIMIT (1u << 24)
#define UNKNOWN UINT64_MAX
#define CM_RESTART 65536         /* least content between two starts of the CM state */
enum { F_SIZE = 1, F_SUM = 2 };

const char *aer_version(void) { return AER_VERSION; }

const char *aer_strerror(aer_status st) {
    switch (st) {
    case AER_OK: return "OK";
    case AER_MORE: return "MORE";
    case AER_E_TRUNCATED: return "TRUNCATED";
    case AER_E_CORRUPT: return "CORRUPT";
    case AER_E_CHECKSUM: return "CHECKSUM";
    case AER_E_UNSUPPORTED: return "UNSUPPORTED";
    case AER_E_OUTPUT_LIMIT: return "OUTPUT_LIMIT";
    case AER_E_MEMORY_LIMIT: return "MEMORY_LIMIT";
    case AER_E_NOMEM: return "NOMEM";
    case AER_E_PARAM: return "PARAM";
    }
    return "UNKNOWN";
}

void *aer_alloc(const aer_allocator *a, size_t n) {
    if (!n) n = 1;
    return a->alloc ? a->alloc(a->opaque, n) : malloc(n);
}
void aer_dealloc(const aer_allocator *a, void *p) {
    if (!p) return;
    if (a->alloc) a->free(a->opaque, p); else free(p);
}
static int allocator_ok(const aer_allocator *a) { return !a->alloc == !a->free; }

static size_t min_sz(size_t a, size_t b) { return a < b ? a : b; }

/* ---- varint ---- */
size_t aer_put_varint(uint8_t *p, uint64_t v) {
    size_t n = 0;
    while (v >= 128) { p[n++] = (uint8_t)(v | 128); v >>= 7; }
    p[n++] = (uint8_t)v;
    return n;
}
static aer_status get_varint(const uint8_t *p, size_t n, size_t *pos, uint64_t *out) {
    uint64_t v = 0;
    for (unsigned shift = 0;; shift += 7) {
        if (*pos >= n) return AER_E_TRUNCATED;
        uint8_t b = p[(*pos)++];
        if (shift == 63 && b > 1) return AER_E_CORRUPT;
        v |= (uint64_t)(b & 127) << shift;
        if (b < 128) {
            if (!b && shift) return AER_E_CORRUPT;
            *out = v;
            return AER_OK;
        }
    }
}

/* ---- headers ---- */
static const uint8_t MAGIC[4] = {'A', 'E', 'R', 1};

aer_status aer_read_frame_info(const void *src, size_t n, aer_frame_info *out) {
    const uint8_t *p = src;
    for (size_t i = 0; i < 4 && i < n; i++)
        if (p[i] != MAGIC[i]) return AER_E_UNSUPPORTED;
    if (n < 5) return AER_E_TRUNCATED;
    if (p[4] & ~(F_SIZE | F_SUM)) return AER_E_UNSUPPORTED;
    if (n < 6) return AER_E_TRUNCATED;
    if (p[5] < 10 || p[5] > 30) return AER_E_CORRUPT;
    size_t pos = 6;
    uint64_t size = UNKNOWN;
    if (p[4] & F_SIZE) {
        aer_status st = get_varint(p, n, &pos, &size);
        if (st) return st;
        if (size >> 63) return AER_E_CORRUPT;
    }
    if (pos >= n) return AER_E_TRUNCATED;
    if (p[pos] != (uint8_t)XXH64(p, pos, 0)) return AER_E_CORRUPT;
    *out = (aer_frame_info){size, p[5], (p[4] & F_SUM) != 0, pos + 1};
    return AER_OK;
}

aer_status aer_read_block_info(const void *src, size_t n, aer_block_info *out) {
    const uint8_t *p = src;
    if (!n) return AER_E_TRUNCATED;
    unsigned type = p[0] & 7;
    if (type > T_WORDS) return AER_E_UNSUPPORTED;
    if (p[0] & 0x70) return AER_E_CORRUPT;
    int last = (p[0] & TAG_LAST) != 0;
    size_t pos = 1;
    uint64_t raw, comp;
    aer_status st = get_varint(p, n, &pos, &raw);
    if (st) return st;
    if (raw > BLOCK_LIMIT || (!raw && !(type == T_RAW && last))) return AER_E_CORRUPT;
    comp = type == T_RAW ? raw : 1;
    if (type >= T_LZ) {
        st = get_varint(p, n, &pos, &comp);
        if (st) return st;
        if (!comp || comp >= raw) return AER_E_CORRUPT;
    }
    if (((type == T_LZA || type == T_WORDS) && raw > LZA_MAX_RAW) || (type == T_WORDS && (last || !(p[0] & TAG_RESET))) || (type == T_BWT && raw < BWT_MIN_RAW)) return AER_E_CORRUPT;
    *out = (aer_block_info){type, (p[0] & TAG_RESET) != 0, last, (uint32_t)raw, (uint32_t)comp, pos};
    return AER_OK;
}

/* ---- sliding buffer shared by both directions ---- */
typedef struct {
    uint8_t *p;
    size_t cap, window;
    size_t origin;   /* first byte since the last RESET that is still held */
    size_t start;    /* start of the current block */
} hist;

/* Slack of a quarter window keeps the memmove cost at 4 bytes per input byte. */
static size_t hist_capacity(size_t window, size_t block, uint64_t content) {
    size_t slack = window / 4 > block ? window / 4 : block;
    return content < window + slack ? (size_t)content : window + slack;
}
static size_t hist_lo(const hist *h) {
    size_t w = h->start > h->window ? h->start - h->window : 0;
    return w > h->origin ? w : h->origin;
}
/* Makes room for `need` bytes after start; returns how far everything moved. `held` is the end of data. */
static size_t hist_reserve(hist *h, size_t need, size_t held) {
    if (h->start + need <= h->cap) return 0;
    size_t d = hist_lo(h);
    memmove(h->p, h->p + d, held - d);
    h->origin = h->origin > d ? h->origin - d : 0;
    h->start -= d;
    return d;
}

/* ---- encoder ---- */
struct aer_enc {
    aer_params p;
    size_t block;
    hist h;
    size_t fill;         /* end of buffered input */
    uint8_t *obuf;
    uint8_t *side;       /* finished blocks of a whole content or chunk, instead of obuf */
    size_t olen, opos;
    uint64_t total;
    uint32_t since_reset;
    const aer_lza_job *swap;  /* level 10, second pass: block i is taken from swap_from if swap[i].len is set */
    const uint8_t *swap_from;
    int splitting;       /* start..fill is the rest of a block that aer_lz_split has cut */
    int finishing;       /* 1 = finish was called, 2 = LAST was written */
    aer_status err;
    XXH64_state_t sum;
    aer_lz *lz;
    aer_cm *cm;
    aer_cm *probe;       /* level 10: only counts, ahead of cm */
    aer_cm *saved;       /* state before a block that may end up RAW */
    unsigned model, thr, code;
    int cm_live;         /* model state exists since the last RESET */
    uint64_t cm_next;    /* earliest content offset where it may start again */
    int cm_lost;         /* the model saw a block the decoder will not: RESET next */
    size_t planned;      /* level 10: end of the input that model and threshold were chosen for */
    uint64_t spent;      /* level 10: decode cycles estimated so far */
};

/* Archive decode budget: 10 s per 100 MiB plus 0.25 s per file is 305 and 800 M cycles at 3.2 GHz. Planning for less
   leaves room for a loaded machine. */
enum { BUDGET_PER_BYTE = 270, BUDGET_START = 540000000, THR_MIN = 120, L_CM = 10, L_MAX = 11, L_PACK = 12,
       SWAP_CYCLES = 12, CYCLES_PER_BYTE = 22000, CYCLES_SPARE = 1700000000,
       SAMPLE = 32768 };           /* bytes that cm_hopeless codes on trial */
/* Decoder heap that level 10 and 11 frames stay under, so that the process fits in 256 MiB. */
#define DEC_HEAP ((size_t)244 << 20)

void aer_params_init(aer_params *p) {
    *p = (aer_params){.level = L_CM, .checksum = 1, .content_size = UNKNOWN};
}

static aer_status resolve(aer_params *p) {
    if (p->content_size != UNKNOWN && p->content_size >> 63) return AER_E_PARAM;
    if (p->level < 0 || p->level > L_PACK || p->threads < 0 || !allocator_ok(&p->allocator)) return AER_E_PARAM;
    if (!p->window_log) {
        unsigned w = p->level < 4 ? 20 : p->level < 9 ? 24 : p->level < L_PACK ? 27 : 26;
        while (w > 10 && p->content_size <= (uint64_t)1 << (w - 1)) w--;
        p->window_log = w;
    }
    if (p->window_log < 10 || p->window_log > 30) return AER_E_PARAM;
    uint32_t bmax = p->window_log < 24 ? 1u << p->window_log : BLOCK_LIMIT;
    uint32_t usual = p->level >= L_CM ? 1u << 20 : 1u << 18;   /* the CM state spans blocks */
    if (!p->block_size) p->block_size = bmax < usual ? bmax : usual;
    if (p->block_size > bmax) return AER_E_PARAM;
    /* The model may not start again within CM_RESTART bytes; an earlier RESET would leave only RAW blocks. */
    uint32_t least = (CM_RESTART + p->block_size - 1) / p->block_size;
    if (p->level == L_PACK) p->block_size = 1u << (p->window_log < 26 ? p->window_log : 26), p->reset_blocks = 0;
    if (p->level >= L_CM && p->reset_blocks && p->reset_blocks < least) p->reset_blocks = least;
    return AER_OK;
}

size_t aer_compress_bound(size_t n) {
    /* Default blocks hold at least 1024 bytes. */
    size_t extra = 21 + 5 * (n / 1024 + 2);
    return n > SIZE_MAX - extra ? SIZE_MAX : n + extra;
}

/* Level 12 codes chunks that share nothing. */
static size_t enc_obuf_size(const aer_params *p) { return p->level == L_PACK ? 32 : p->block_size + 32; }
static size_t enc_hist_size(const aer_params *p) {
    if (p->level == L_PACK) return min_sz(p->block_size, p->content_size);
    return hist_capacity((size_t)1 << p->window_log, p->block_size, p->content_size);
}

/* Largest table size useful for n bytes that keeps the decoder within DEC_HEAP. A window that cannot fit
   anyway does not shrink the tables below 16 MiB. */
static unsigned cm_size_code(uint64_t n, size_t hist_cap, size_t block) {
    unsigned s = aer_cm_size_code(n);
    while (s > 8 && hist_cap + block + aer_cm_memory(s) > DEC_HEAP) s--;
    return s;
}

size_t aer_encoder_memory(const aer_params *in) {
    aer_params p = *in;
    if (resolve(&p)) return 0;
    size_t cap = enc_hist_size(&p);
    size_t base = sizeof(aer_enc) + (cap ? cap : 1) + enc_obuf_size(&p);
    if (p.level == L_PACK) return base + aer_pack_memory((uint32_t)cap, p.threads) + cap + 4;
    if (p.level < L_CM) return base + (p.level ? aer_lz_memory(p.level, p.window_log) : 0);
    base += aer_cm_memory(cm_size_code(p.content_size, cap, p.block_size)) * (p.level == L_MAX ? 2 : 3);
    if (p.level == L_MAX) return base;
    return base + aer_cm_memory(0) + SAMPLE +             /* cm_hopeless */
           2 * (cap + cap / 1024 * 5 + 64) + aer_pack_memory((uint32_t)min_sz(cap, PACK_MAX), p.threads) + min_sz(cap, PACK_MAX);
}

void aer_enc_free(aer_enc *e) {
    if (!e) return;
    aer_allocator a = e->p.allocator;
    if (e->lz) aer_lz_free(e->lz);
    aer_cm_free(e->cm);
    aer_cm_free(e->probe);
    aer_cm_free(e->saved);
    aer_dealloc(&a, e->h.p);
    aer_dealloc(&a, e->obuf);
    aer_dealloc(&a, e->side);
    aer_dealloc(&a, e);
}

aer_status aer_enc_new(aer_enc **out, const aer_params *in) {
    *out = NULL;
    aer_params p = *in;
    aer_status st = resolve(&p);
    if (st) return st;
    aer_enc *e = aer_alloc(&p.allocator, sizeof *e);
    if (!e) return AER_E_NOMEM;
    memset(e, 0, sizeof *e);
    e->p = p;
    e->block = p.block_size;
    e->h.window = (size_t)1 << p.window_log;
    e->h.cap = enc_hist_size(&p);
    e->h.p = aer_alloc(&p.allocator, e->h.cap);
    e->obuf = aer_alloc(&p.allocator, enc_obuf_size(&p));
    int lz = p.level && p.level < L_CM;
    if (lz) e->lz = aer_lz_new(&p.allocator, p.level, p.window_log);
    if (!e->h.p || !e->obuf || (lz && !e->lz)) { aer_enc_free(e); return AER_E_NOMEM; }
    XXH64_reset(&e->sum, 0);

    /* A single-block frame states its size in the block header already. */
    int with_size = p.content_size != UNKNOWN && p.content_size > e->block;
    uint8_t *o = e->obuf;
    memcpy(o, MAGIC, 4);
    o[4] = (uint8_t)((with_size ? F_SIZE : 0) | (p.checksum ? F_SUM : 0));
    o[5] = (uint8_t)p.window_log;
    e->olen = 6;
    if (with_size) e->olen += aer_put_varint(o + 6, p.content_size);
    o[e->olen] = (uint8_t)XXH64(o, e->olen, 0);
    e->olen++;
    *out = e;
    return AER_OK;
}

/* Both objects start afresh with tables of size `code`. */
static aer_status cm_tables(aer_enc *e, unsigned code) {
    aer_cm_free(e->cm);
    aer_cm_free(e->probe);
    aer_cm_free(e->saved);
    e->probe = e->saved = NULL;
    e->cm = aer_cm_new(&e->p.allocator, code);
    if (e->p.level < L_MAX) e->probe = aer_cm_new(&e->p.allocator, code);
    e->code = code;
    return e->cm && (e->probe || e->p.level == L_MAX) ? AER_OK : AER_E_NOMEM;
}

/* Input that level 10 buffers before its first block, to plan for all of it. The history buffer has the room anyway. */
static size_t cm_ahead(const aer_enc *e) {
    size_t r = e->p.reset_blocks;
    return r && r < e->h.cap / e->block ? r * e->block : e->h.cap;
}

/* Decode cycles left for the bytes up to `got`, in units of the estimate. */
static uint64_t cm_budget(const aer_enc *e, uint64_t got, uint64_t size) {
    /* The start allowance arrives with the bytes; without a known size it is all there at once. */
    uint64_t c = got * BUDGET_PER_BYTE + (size == UNKNOWN ? BUDGET_START : (BUDGET_START * UINT64_C(1024) / size * got) >> 10);
    /* Long content misses the caches more often: decoding 48 and 80 MB took up to 23% more than the estimate with
       64 MiB of tables, 11% with 8 MiB, 4% with 4 MiB. It also lacks the slack that many start allowances leave. */
    if (size > BLOCK_LIMIT) c = c / 100 * (e->code > 7 ? 74 : e->code == 7 ? 82 : 88);
    return c > e->spent ? c - e->spent : 0;
}

/* Bytes close to uniformly distributed, so that coding them may fail. */
static int looks_random(const uint8_t *x, size_t n) {
    uint64_t count[256] = {0}, sum = 0;
    for (size_t i = 0; i < n; i++) count[x[i]]++;
    for (int i = 0; i < 256; i++) sum += count[i] * count[i];
    return n >= 4096 && sum * 256 < (uint64_t)n * n / 2 * 3;
}

/* The block will be stored: its bytes are spread evenly, the probe foresaw almost none of them, and neither end shrinks. */
static int cm_hopeless(const aer_enc *e, const uint8_t *x, size_t n, const aer_cm_tally *y) {
    uint64_t sure = y->flagged;
    for (int i = 128; i < 256; i++) sure += y->hist[i];
    if (sure > n / 64 || !looks_random(x, n)) return 0;
    aer_cm *t = aer_cm_new(&e->p.allocator, 0);
    uint8_t *o = aer_alloc(&e->p.allocator, SAMPLE);
    uint32_t k = (uint32_t)min_sz(n, SAMPLE);
    int r = t && o && !aer_cm_encode(t, x, 0, 0, k, o, k - 1);
    if (r) {
        aer_cm_reset(t);
        r = !aer_cm_encode(t, x + n - k, 0, 0, k, o, k - 1);
    }
    aer_dealloc(&e->p.allocator, o);
    aer_cm_free(t);
    return r;
}
/* Tallies start..end block by block, without the blocks that cost the decoder only a copy. */
static void cm_tally(aer_enc *e, uint32_t lo, uint32_t start, uint32_t end, aer_cm_tally *y) {
    memset(y, 0, sizeof *y);
    for (uint32_t s = start, n; s < end; s += n) {
        aer_cm_tally one = {0};
        n = (uint32_t)min_sz(end - s, e->block);
        aer_cm_probe(e->probe, e->h.p, lo, s, s + n, &one);
        if (cm_hopeless(e, e->h.p + s, n, &one)) continue;
        y->flagged += one.flagged;
        y->mixed += one.mixed;
        for (int i = 0; i < 256; i++) y->hist[i] += one.hist[i];
    }
}

/* Chooses table size, model and threshold for all buffered input; once past that input, the threshold of each
   block, or all of them if the state is fresh. */
static aer_status cm_plan(aer_enc *e, uint32_t lo, uint32_t start, uint32_t end, int fresh) {
    uint64_t begin = e->total - (e->fill - start);       /* bytes before start */
    uint64_t size = e->finishing ? e->total : e->p.content_size;
    if (e->p.level == L_MAX) {
        aer_status st = e->cm ? AER_OK : cm_tables(e, cm_size_code(size, e->h.cap, e->block));
        if (st) return st;
        e->model = 3;
        e->thr = 250;
    } else if (start >= e->planned) {
        if (fresh) end = start + (uint32_t)min_sz(e->fill - start, cm_ahead(e));
        uint64_t got = begin + (end - start);
        aer_cm_tally y;
        if (fresh) {
            unsigned code = cm_size_code(size, e->h.cap, e->block);
            for (;; code = code > 7 ? 7 : code - 1) {
                aer_status st = e->cm && e->code == code ? AER_OK : cm_tables(e, code);
                if (st) return st;
                aer_cm_reset(e->probe);
                cm_tally(e, lo, start, end, &y);
                aer_cm_choose(&y, cm_budget(e, got, size), 0, &e->model, &e->thr);
                /* On long content smaller tables save more time than flagging unlikely bytes, for the same size. */
                if (e->thr >= THR_MIN || code <= 6 || size <= BLOCK_LIMIT) break;
            }
        } else {
            cm_tally(e, lo, start, end, &y);
            aer_cm_choose(&y, cm_budget(e, got, size), 1, &e->model, &e->thr);
        }
        e->planned = end;
    }
    if (fresh) aer_cm_model(e->cm, e->model);
    aer_cm_threshold(e->cm, e->thr);
    return AER_OK;
}

/* Encodes start..fill, or its first part. `last`: the input ends at fill. */
static aer_status enc_block(aer_enc *e, int last) {
    hist *h = &e->h;
    size_t n = e->fill - h->start;
    int reset = e->total == n || (e->p.reset_blocks && e->since_reset == e->p.reset_blocks) || e->cm_lost;
    if (reset) {
        h->origin = h->start;
        e->since_reset = 0;
        if (e->lz) aer_lz_reset(e->lz);
        e->cm_live = e->cm_lost = 0;
    }
    e->since_reset++;
    if (e->lz && n > 2)
        n = aer_lz_split(e->lz, h->p, (uint32_t)hist_lo(h), (uint32_t)h->start, (uint32_t)e->fill) - h->start;
    else if (n > e->block) n = e->block;
    int rest = h->start + n < e->fill;
    e->splitting = e->lz && rest;
    if (rest) last = 0;
    else if (last) e->finishing = 2;
    const uint8_t *x = h->p + h->start;
    uint8_t *o = e->obuf;
    unsigned type = T_RAW;
    uint64_t spent = e->spent;
    int saved = 0, started = 0;
    size_t comp = 0, pos = 1 + aer_put_varint(o + 1, n);
    const aer_lza_job *swap = e->swap ? &e->swap[h->start / e->block] : NULL;
    if (swap && swap->len) {
        memcpy(o, e->swap_from + swap->at, pos = swap->len);
        type = o[0] & 7;
        e->spent += SWAP_CYCLES * (uint64_t)n;
        spent = e->spent;
    } else if (n > 1 && !memcmp(x, x + 1, n - 1)) {
        type = T_RUN;
        o[pos++] = x[0];
    } else if (e->p.level && n > 2) {
        /* Encode after the widest length field, then close the gap. */
        uint32_t lo = (uint32_t)hist_lo(h), a = (uint32_t)h->start, b = (uint32_t)(h->start + n);
        if (e->lz) comp = aer_lz_encode(e->lz, h->p, lo, a, b, o + 16, n - 1);
        else if (e->cm_live || e->total - (e->fill - a) >= e->cm_next) {
            started = !e->cm_live;
            aer_status st = cm_plan(e, lo, a, b, !e->cm_live);
            if (st) return st;
            if (e->cm_live && looks_random(x, n)) {
                if (!e->saved) e->saved = aer_cm_new(&e->p.allocator, e->code);
                if (!e->saved) return AER_E_NOMEM;
                aer_cm_copy(e->saved, e->cm);
                saved = 1;
            }
            uint64_t before = aer_cm_cycles(e->cm);
            comp = aer_cm_encode(e->cm, h->p, lo, a, b, o + 16, n - 1);
            e->spent += aer_cm_cycles(e->cm) - before;
            e->cm_live = 1;
        }
        size_t k = comp ? aer_put_varint(o + pos, comp) : 0;
        if (comp && comp + k < n) {
            type = e->lz ? T_LZ : T_CM;
            pos += k;
            memmove(o + pos, o + 16, comp);
            pos += comp;
        }
    }
    if (type == T_CM && started) e->cm_next = e->total - (e->fill - h->start) + CM_RESTART;
    if (type == T_RAW && !(swap && swap->len)) {   /* the decoder's model does not see this block */
        if (started) e->cm_live = 0;
        else if (saved) aer_cm_copy(e->cm, e->saved);
        else if (e->cm_live) e->cm_lost = 1;
    }
    if (type == T_RAW) e->spent = spent;      /* copying costs the decoder nothing */
    if (type == T_RAW && n && !(swap && swap->len)) { memcpy(o + pos, x, n); pos += n; }
    o[0] = (uint8_t)(type | (reset ? TAG_RESET : 0) | (last ? TAG_LAST : 0));
    h->start += n;
    if (last && e->p.checksum) {
        uint32_t s = (uint32_t)XXH64_digest(&e->sum);
        for (int i = 0; i < 4; i++) o[pos++] = (uint8_t)(s >> (8 * i));
    }
    e->olen = pos;
    e->opos = 0;
    return AER_OK;
}

static size_t drain(aer_enc *e, uint8_t *out, size_t cap) {
    size_t n = min_sz(e->olen - e->opos, cap);
    if (n) memcpy(out, (e->side ? e->side : e->obuf) + e->opos, n);
    e->opos += n;
    if (e->side && e->opos == e->olen) { aer_dealloc(&e->p.allocator, e->side); e->side = NULL; }
    return n;
}

static size_t put_sum(const aer_enc *e, uint8_t *o) {
    uint32_t s = (uint32_t)XXH64_digest(&e->sum);
    for (int i = 0; i < 4; i++) o[i] = (uint8_t)(s >> (8 * i));
    return 4;
}
/* Codes x[0..n) as LZA or BWT blocks into a new buffer, checksum included if `last`. Returns the size, 0 if it does not shrink that way,
   SIZE_MAX if there is no memory. */
static size_t enc_pack(const aer_enc *e, int how, int last, const uint8_t *x, size_t n, uint8_t **out) {
    const aer_allocator *a = &e->p.allocator;
    size_t z = 0;
    *out = NULL;
    for (size_t at = 0; at < n; at += PACK_MAX) {
        uint32_t k = (uint32_t)min_sz(n - at, PACK_MAX);
        uint8_t *part = NULL;
        size_t m = aer_pack(a, e->p.threads, how, !at, last && at + k == n, x + at, k, &part);
        int none = !m;
        uint8_t *all = m && m != SIZE_MAX ? aer_alloc(a, z + m + 4) : NULL;
        if (all) {
            if (z) memcpy(all, *out, z);
            memcpy(all + z, part, m);
        }
        aer_dealloc(a, part);
        aer_dealloc(a, *out);
        *out = all;
        if (!all) return none ? 0 : SIZE_MAX;
        z += m;
    }
    return z + (last && e->p.checksum ? put_sum(e, *out + z) : 0);
}
static aer_status enc_chunk(aer_enc *e, int last) {
    size_t n = e->fill - e->h.start;
    if (!n) return enc_block(e, last);
    e->opos = 0;
    e->olen = enc_pack(e, PACK_FAST, last, e->h.p, n, &e->side);
    if (e->olen == SIZE_MAX) { e->olen = 0; return AER_E_NOMEM; }
    if (last) e->finishing = 2;
    e->fill = 0;
    return AER_OK;
}

/* Level 10 with the whole content at hand: mixer, dense BWT or LZA blocks, or the mixer with single LZA blocks, whichever costs least
   when CYCLES_PER_BYTE decode cycles above the budget count as one byte (about 145 KB per second). A file may exceed the budget by CYCLES_SPARE,
   half a second, for free: most files stay below it. */
typedef struct { uint8_t *p; size_t n; uint64_t cycles, cost; } packed;
typedef struct { size_t cm; uint64_t cycles; double loss; uint32_t i; } price;
static uint64_t cycle_limit(uint64_t n) { return n * 305 + 800000000; }
static int by_loss(const void *a, const void *b) {
    const price *x = a, *y = b;
    return x->loss < y->loss ? -1 : x->loss > y->loss ? 1 : x->i < y->i ? -1 : 1;
}
static packed priced(packed c, uint64_t n) {
    uint64_t limit = cycle_limit(n);
    c.cost = c.n + (c.cycles > limit + CYCLES_SPARE ? (c.cycles - limit) / CYCLES_PER_BYTE : 0);
    return c;
}
static void keep_better(const aer_enc *e, packed *best, packed c) {
    int win = c.n && c.cost < best->cost;
    aer_dealloc(&e->p.allocator, win ? best->p : c.p);
    if (win) *best = c;
}
/* All blocks through enc_block. y: per block, may be NULL. */
static aer_status enc_whole(aer_enc *e, price *y, packed *out) {
    size_t n = (size_t)e->total;
    *out = (packed){.p = aer_alloc(&e->p.allocator, n + n / 1024 * 5 + 64)};
    if (!out->p) return AER_E_NOMEM;
    e->h.start = e->h.origin = 0;
    e->finishing = 1;
    e->spent = e->cm_next = 0;
    e->cm_live = e->cm_lost = 0;
    e->planned = 0;
    while (e->finishing != 2) {
        uint64_t before = e->spent;
        uint32_t i = (uint32_t)(e->h.start / e->block);
        aer_status st = enc_block(e, 1);
        if (st) { aer_dealloc(&e->p.allocator, out->p); out->p = NULL; return st; }
        if (y) y[i] = (price){.cm = e->olen, .cycles = e->spent - before, .i = i};
        memcpy(out->p + out->n, e->obuf, e->olen);
        out->n += e->olen;
    }
    out->cycles = e->spent / 3 * 4;                     /* measured on general: the plan's estimate is about a third low */
    *out = priced(*out, n);
    return AER_OK;
}
/* Whether a decoder with the default limit, on one thread, has the memory for the blocks in z. Without a known size its history alone takes 160 MiB. */
static int bwt_fits(const aer_enc *e, const uint8_t *z, size_t n) {
    size_t w = (size_t)1 << e->p.window_log, input = 0, work = 0;
    aer_limits l;
    aer_limits_init(&l);
    for (size_t at = 0; at < n;) {                      /* 4096: more than the decoder itself */
        aer_block_info b;
        if (aer_read_block_info(z + at, n - at, &b)) return 0;
        size_t need = b.type == T_BWT ? aer_bwt_decode_memory(b.raw_len, 1) : 0;
        if (need > work) work = need;
        if (need && b.payload_len > input) input = b.payload_len;       /* both buffers stay as large as they once were */
        at += b.header_size + b.payload_len;
        if (b.last) break;
    }
    return 4096 + hist_capacity(w, min_sz(w, BLOCK_LIMIT), e->p.content_size) + input + work <= l.max_memory;
}
static aer_status enc_choose(aer_enc *e) {
    const aer_allocator *a = &e->p.allocator;
    const uint8_t *x = e->h.p;
    size_t n = (size_t)e->total, blocks = (n + e->block - 1) / e->block;
    price *y = aer_alloc(a, blocks * sizeof *y);
    aer_lza_job *swap = aer_alloc(a, blocks * sizeof *swap);
    packed best = {0}, lza = {0}, c;
    aer_status st = y && swap ? enc_whole(e, y, &best) : AER_E_NOMEM;
    if (st) goto done;
    uint64_t cycles = best.cycles;
    c.n = enc_pack(e, PACK_BWT, 1, x, n, &c.p);
    if (c.n == SIZE_MAX) { st = AER_E_NOMEM; goto done; }
    c.cycles = 80 * (uint64_t)n + 750 * (uint64_t)c.n;
    if (c.n && !bwt_fits(e, c.p, c.n)) c.n = 0;
    keep_better(e, &best, priced(c, n));
    if (best.cost > best.n && e->block == LZA_MAX_RAW) {
        lza.n = enc_pack(e, PACK_LZA, 1, x, n, &lza.p);
        if (lza.n == SIZE_MAX) { st = AER_E_NOMEM; goto done; }
        size_t at = 0;
        for (size_t i = 0; i < blocks; i++) {
            aer_block_info b;
            if (aer_read_block_info(lza.p + at, lza.n - at, &b)) { st = AER_E_CORRUPT; goto done; }
            swap[i] = (aer_lza_job){.at = at, .raw = (uint32_t)(b.header_size + b.payload_len)};
            at += swap[i].raw;
            y[i].loss = ((double)swap[i].raw - (double)y[i].cm) / ((double)y[i].cycles / 3 * 4 + 1);
        }
        qsort(y, blocks, sizeof *y, by_loss);
        for (size_t i = 0; i < blocks && cycles > cycle_limit(n) && y[i].loss * (double)CYCLES_PER_BYTE < 1; i++) {
            swap[y[i].i].len = swap[y[i].i].raw;
            cycles -= y[i].cycles / 3 * 4;
            cycles += (uint64_t)SWAP_CYCLES * e->block;
        }
        e->swap = swap;
        e->swap_from = lza.p;
        st = enc_whole(e, NULL, &c);
        e->swap = NULL;
        if (st) goto done;
        keep_better(e, &best, c);
    }
    e->side = best.p;
    e->olen = best.n;
    e->opos = 0;
    best.p = NULL;
done:
    aer_dealloc(a, lza.p);
    aer_dealloc(a, best.p);
    aer_dealloc(a, swap);
    aer_dealloc(a, y);
    return st;
}

aer_status aer_enc_update(aer_enc *e, const void *in, size_t in_len, size_t *consumed,
                          void *out, size_t out_cap, size_t *produced) {
    const uint8_t *src = in;
    *consumed = *produced = 0;
    if (e->err) return e->err;
    if (e->finishing || in_len > e->p.content_size - e->total) return e->err = AER_E_PARAM;
    for (;;) {
        if (e->opos < e->olen) {
            *produced += drain(e, (uint8_t *)out + *produced, out_cap - *produced);
            if (e->opos < e->olen) return AER_MORE;
        }
        size_t left = in_len - *consumed;
        if (!left) return AER_OK;
        /* A full block waits for one more byte, so that the final block can carry LAST. */
        size_t want = e->p.level == L_PACK ? e->h.cap : e->p.level == L_CM && e->total == e->fill - e->h.start ? cm_ahead(e) : e->block;
        if (e->splitting || e->fill - e->h.start >= want) {
            if ((e->err = e->p.level == L_PACK ? enc_chunk(e, 0) : enc_block(e, 0)) != AER_OK) return e->err;
            continue;
        }
        size_t n = min_sz(left, want - (e->fill - e->h.start));
        size_t d = hist_reserve(&e->h, e->fill - e->h.start + n, e->fill);
        if (d) {
            e->fill -= d;
            if (e->lz) aer_lz_slide(e->lz, (uint32_t)d);
            if (e->cm) aer_cm_slide(e->cm, (uint32_t)d);
            if (e->probe) aer_cm_slide(e->probe, (uint32_t)d);
            e->planned -= min_sz(e->planned, d);
        }
        memcpy(e->h.p + e->fill, src + *consumed, n);
        XXH64_update(&e->sum, src + *consumed, n);
        e->fill += n;
        e->total += n;
        *consumed += n;
    }
}

aer_status aer_enc_finish(aer_enc *e, void *out, size_t out_cap, size_t *produced) {
    *produced = 0;
    if (e->err) return e->err;
    if (e->p.content_size != UNKNOWN && e->total != e->p.content_size) return e->err = AER_E_PARAM;
    for (;;) {
        *produced += drain(e, out ? (uint8_t *)out + *produced : NULL, out_cap - *produced);
        if (e->opos < e->olen) return AER_MORE;
        if (e->finishing == 2) return AER_OK;
        int whole = !e->finishing && e->p.level == L_CM && !e->p.reset_blocks && e->total >= BWT_MIN_RAW && e->total == e->fill - e->h.start &&
                    e->h.window >= min_sz((size_t)e->total, PACK_MAX);   /* blocks and distances of aer_pack stay below that */
        e->finishing = 1;
        if ((e->err = whole ? enc_choose(e) : e->p.level == L_PACK ? enc_chunk(e, 1) : enc_block(e, 1)) != AER_OK) return e->err;
    }
}

aer_status aer_encode(void *dst, size_t dst_cap, size_t *dst_len, const void *src, size_t src_len,
                      const aer_params *in) {
    aer_params p = *in;
    aer_enc *e;
    size_t used, n1 = 0, n2 = 0;
    *dst_len = 0;
    if (p.content_size == UNKNOWN) p.content_size = src_len;
    aer_status st = aer_enc_new(&e, &p);
    if (st) return st;
    st = aer_enc_update(e, src, src_len, &used, dst, dst_cap, &n1);
    if (!st) st = aer_enc_finish(e, dst ? (uint8_t *)dst + n1 : NULL, dst_cap - n1, &n2);
    aer_enc_free(e);
    if (st == AER_MORE) return AER_E_OUTPUT_LIMIT;
    if (!st) *dst_len = n1 + n2;
    return st;
}

/* ---- decoder ---- */
enum { S_FRAME, S_BLOCK, S_PAYLOAD, S_FLUSH, S_SUM, S_DONE };
struct aer_dec {
    aer_limits lim;
    int state;
    aer_status err;
    uint8_t head[24];        /* partial frame header, block header or checksum */
    size_t have;
    aer_frame_info info;
    aer_block_info b;
    hist h;
    uint8_t *ibuf;
    size_t icap;
    aer_cm *cm;
    unsigned cfg;
    int cm_live;             /* model state exists since the last RESET */
    uint64_t cm_next;        /* earliest content offset where it may start again */
    size_t got;              /* payload bytes received */
    aer_unpack *u;           /* for LZA blocks */
    size_t ucap;             /* its memory */
    uint8_t *bwt;            /* work space of BWT blocks */
    size_t bcap;
    size_t ahead;            /* content of the LZA blocks received and not yet rebuilt */
    int words;               /* since the last RESET blocks hold coded text: h is that text from its dictionary on, positions count from there */
    const uint8_t *text;     /* next byte to deliver, `left` of them */
    size_t left;
    int hold;                /* they lie in a slot of u */
    uint64_t total;
    XXH64_state_t sum;
};

void aer_limits_init(aer_limits *l) {
    *l = (aer_limits){.max_output = (uint64_t)1 << 32, .max_memory = (size_t)256 << 20};
}

aer_status aer_dec_new(aer_dec **out, const aer_limits *l) {
    *out = NULL;
    if (!allocator_ok(&l->allocator)) return AER_E_PARAM;
    if (l->max_memory < sizeof(aer_dec)) return AER_E_MEMORY_LIMIT;
    aer_dec *d = aer_alloc(&l->allocator, sizeof *d);
    if (!d) return AER_E_NOMEM;
    memset(d, 0, sizeof *d);
    d->lim = *l;
    XXH64_reset(&d->sum, 0);
    *out = d;
    return AER_OK;
}

void aer_dec_free(aer_dec *d) {
    if (!d) return;
    aer_allocator a = d->lim.allocator;
    aer_dealloc(&a, d->h.p);
    aer_dealloc(&a, d->ibuf);
    aer_cm_free(d->cm);
    aer_unpack_free(d->u);
    aer_dealloc(&a, d->bwt);
    aer_dealloc(&a, d);
}

static aer_status dec_frame(aer_dec *d) {
    aer_status st = aer_read_frame_info(d->head, d->have, &d->info);
    if (st) return st;
    uint64_t size = d->info.content_size;
    if (size != UNKNOWN && size > d->lim.max_output) return AER_E_OUTPUT_LIMIT;
    size_t w = (size_t)1 << d->info.window_log;
    size_t cap = hist_capacity(w, min_sz(w, BLOCK_LIMIT), size);
    if (cap > d->lim.max_memory - sizeof *d) return AER_E_MEMORY_LIMIT;
    d->h.p = aer_alloc(&d->lim.allocator, cap);
    if (!d->h.p) return AER_E_NOMEM;
    d->h.cap = cap;
    d->h.window = w;
    return AER_OK;
}

static size_t dec_room(const aer_dec *d) {
    size_t used = sizeof *d + d->h.cap + d->icap + d->ucap + d->bcap + (d->cm ? aer_cm_memory(d->cfg) : 0);
    return used < d->lim.max_memory ? d->lim.max_memory - used : 0;
}

/* Work space is kept from block to block. If `need` bytes do not fit, gives back what the block at hand does not use: any of it may come again. */
static size_t dec_make_room(aer_dec *d, size_t need, int bwt, int lza) {
    if (need > dec_room(d) && !lza) {
        aer_unpack_free(d->u);
        d->u = NULL;
        d->ucap = 0;
    }
    if (need > dec_room(d) && !bwt) {
        aer_dealloc(&d->lim.allocator, d->bwt);
        d->bwt = NULL;
        d->bcap = 0;
    }
    if (need > dec_room(d) && !d->cm_live) {
        aer_cm_free(d->cm);
        d->cm = NULL;
    }
    return dec_room(d);
}

static void dec_reserve(aer_dec *d, size_t raw) {
    size_t moved = hist_reserve(&d->h, raw, d->h.start);
    if (d->cm) aer_cm_slide(d->cm, (uint32_t)moved);
}

static int in_ring(unsigned type) { return type == T_LZA || type == T_WORDS; }
static aer_status dec_block_header(aer_dec *d) {
    aer_status st = aer_read_block_info(d->head, d->have, &d->b);
    if (st) return st;
    const aer_block_info *b = &d->b;
    if (b->raw_len > d->h.window || (!d->total && !d->ahead && !d->words && !b->reset)) return AER_E_CORRUPT;
    if (b->reset) {                                     /* the ring is empty if this leaves or enters coded text */
        d->words = b->type == T_WORDS;
        if (d->words) d->h.start = d->h.origin = 0;
    }
    if (d->words) {                                     /* no more of it than of content or window; dec_text counts the content */
        if (b->raw_len > min_sz(d->h.cap, d->h.window) - d->h.start - d->ahead || (b->type != T_LZA && b->type != T_WORDS && (b->type > T_RUN || b->raw_len > LZA_MAX_RAW))) return AER_E_CORRUPT;
    } else {
        uint64_t size = d->info.content_size, sum = d->total + d->ahead + b->raw_len;
        if (size != UNKNOWN && (sum > size || (b->last && sum != size))) return AER_E_CORRUPT;
        if (sum > d->lim.max_output) return AER_E_OUTPUT_LIMIT;
    }
    if (in_ring(b->type)) {
        if (!d->u) {
            size_t room = dec_make_room(d, aer_unpack_memory(d->lim.threads), 0, 1);
            d->u = aer_unpack_new(&d->lim.allocator, d->lim.threads, room, &d->ucap);
            if (!d->u) return d->ucap ? AER_E_NOMEM : AER_E_MEMORY_LIMIT;
        }
    } else {
        if (b->type >= T_LZ && b->payload_len > d->icap) {
            /* Exactly what is needed: its size must not depend on the free memory, which depends on the threads. */
            if (b->payload_len - d->icap > dec_make_room(d, b->payload_len - d->icap, 0, 0)) return AER_E_MEMORY_LIMIT;
            aer_dealloc(&d->lim.allocator, d->ibuf);
            d->icap = 0;
            d->ibuf = aer_alloc(&d->lim.allocator, b->payload_len);
            if (!d->ibuf) return AER_E_NOMEM;
            d->icap = b->payload_len;
        }
        dec_reserve(d, b->raw_len);
    }
    if (b->reset) {
        if (!in_ring(b->type)) d->h.origin = d->h.start;
        d->cm_live = 0;
    }
    d->got = 0;
    return AER_OK;
}

/* Counts n new bytes at the end of the history; they are delivered next. */
static void dec_done(aer_dec *d, size_t n) {
    if (n) XXH64_update(&d->sum, d->h.p + d->h.start, n);
    d->total += n;
    d->text = d->h.p + d->h.start;
    d->left = n;
    d->h.start += n;
}
/* The same for n bytes of coded text at the end of the history, which stand for x[0..len). last: no block follows. */
static aer_status dec_text(aer_dec *d, size_t n, const uint8_t *x, size_t len, int last) {
    uint64_t size = d->info.content_size, sum = d->total + len;
    if (size != UNKNOWN && (sum > size || (last && sum != size))) return AER_E_CORRUPT;
    if (sum > d->lim.max_output) return AER_E_OUTPUT_LIMIT;
    if (len) XXH64_update(&d->sum, x, len);
    d->total = sum;
    d->text = x;
    d->left = len;
    d->h.start += n;
    return AER_OK;
}

/* The first CM block after a RESET decides the configuration and starts from the initial state. */
static aer_status dec_cm_start(aer_dec *d) {
    unsigned cfg = d->ibuf[0];
    size_t need = aer_cm_memory(cfg);
    if (!need || d->total < d->cm_next) return AER_E_CORRUPT;
    d->cm_next = d->total + CM_RESTART;
    if (d->cm && cfg == d->cfg) aer_cm_reset(d->cm);
    else {
        aer_cm_free(d->cm);
        d->cm = NULL;
        if (need > dec_make_room(d, need, 0, 0)) return AER_E_MEMORY_LIMIT;
        d->cm = aer_cm_new(&d->lim.allocator, cfg);
        if (!d->cm) return AER_E_NOMEM;
        d->cfg = cfg;
    }
    d->cm_live = 1;
    return AER_OK;
}

/* Rebuilds the oldest LZA block. */
static aer_status dec_take(aer_dec *d) {
    hist *h = &d->h;
    aer_lza_job b = *aer_unpack_next(d->u);
    if (b.kind) {
        const uint8_t *x;
        size_t n;
        aer_status st = aer_unpack_text(d->u, h->p, &x, &n);
        if (st) return st;
        d->hold = 1;
        d->ahead -= b.raw;
        return dec_text(d, b.raw, x, n, d->b.last && !d->ahead);
    }
    dec_reserve(d, b.raw);
    aer_status st = aer_unpack_take(d->u, h->p, h->origin, h->window, h->start);
    if (st) return st;
    if (b.reset) h->origin = h->start;
    d->ahead -= b.raw;
    dec_done(d, b.raw);
    return AER_OK;
}

static aer_status dec_payload(aer_dec *d) {
    hist *h = &d->h;
    const aer_block_info *b = &d->b;
    uint8_t *x = h->p + h->start;
    if (b->type == T_RUN) memset(x, d->head[0], b->raw_len);
    if (b->type == T_BWT) {
        size_t need = aer_bwt_decode_memory(b->raw_len, d->lim.threads);
        size_t room = need > d->bcap ? dec_make_room(d, need - d->bcap, 1, 0) + d->bcap : need;
        int threads = d->lim.threads;
        while ((need = aer_bwt_decode_memory(b->raw_len, threads)) > room) if (--threads < 1) return AER_E_MEMORY_LIMIT;
        if (need > d->bcap) {
            aer_dealloc(&d->lim.allocator, d->bwt);
            d->bcap = 0;
            d->bwt = aer_alloc(&d->lim.allocator, need);
            if (!d->bwt) return AER_E_NOMEM;
            d->bcap = need;
        }
        aer_status st = aer_bwt_decode(d->bwt, threads, d->ibuf, b->payload_len, x, b->raw_len);
        if (st) return st;
    } else if (b->type >= T_LZ) {
        uint32_t lo = (uint32_t)hist_lo(h), start = (uint32_t)h->start, end = start + b->raw_len;
        aer_status st = b->type == T_CM && !d->cm_live ? dec_cm_start(d) : AER_OK;
        if (!st) st = b->type == T_LZ ? aer_lz_decode(d->ibuf, b->payload_len, h->p, lo, start, end)
                                      : aer_cm_decode(d->cm, d->ibuf, b->payload_len, h->p, lo, start, end);
        if (st) return st;
    }
    if (d->words) {
        size_t n;
        const uint8_t *y = x;
        aer_status st = aer_unpack_expand(d->u, y, b->raw_len, &y, &n);
        return st ? st : dec_text(d, b->raw_len, y, n, b->last);
    }
    dec_done(d, b->raw_len);
    return AER_OK;
}

aer_status aer_dec_update(aer_dec *d, const void *in, size_t in_len, size_t *consumed,
                          void *out, size_t out_cap, size_t *produced) {
    const uint8_t *src = in;
    size_t ip = 0, op = 0;
    aer_status st = d->err;
    while (!st) {
        switch (d->state) {
        case S_FRAME:
        case S_BLOCK:
            /* LZA blocks wait until the ring is full, the input at hand ends, or another block follows. */
            if (d->ahead && !d->have && (d->b.last || ip == in_len || (src[ip] & 7) != T_LZA || (d->words && src[ip] & TAG_RESET) || !aer_unpack_slot(d->u))) {
                st = dec_take(d);
                d->state = S_FLUSH;
                break;
            }
            /* Headers are at most 17 bytes, so reparsing after each byte is cheap. */
            if (ip == in_len) { st = AER_MORE; break; }
            d->head[d->have++] = src[ip++];
            st = d->state == S_FRAME ? dec_frame(d) : dec_block_header(d);
            if (st == AER_E_TRUNCATED) { st = AER_OK; break; }
            d->have = 0;
            d->state = d->state == S_FRAME ? S_BLOCK : S_PAYLOAD;
            break;
        case S_PAYLOAD: {
            uint8_t *to = d->b.type == T_RAW ? d->h.p + d->h.start : d->b.type == T_RUN ? d->head : in_ring(d->b.type) ? aer_unpack_slot(d->u) : d->ibuf;
            size_t n = min_sz(d->b.payload_len - d->got, in_len - ip);
            if (n) memcpy(to + d->got, src + ip, n);
            d->got += n;
            ip += n;
            if (d->got < d->b.payload_len) { st = AER_MORE; break; }
            if (in_ring(d->b.type)) {
                int kind = !d->words ? JOB_PLAIN : d->b.type == T_WORDS ? JOB_BOOK : JOB_CODED;
                aer_unpack_put(d->u, &(aer_lza_job){(kind ? d->h.start : (size_t)d->total) + d->ahead, d->b.payload_len, d->b.raw_len, d->b.reset, kind});
                d->ahead += d->b.raw_len;
                d->state = S_BLOCK;
                break;
            }
            st = dec_payload(d);
            d->state = S_FLUSH;
            break;
        }
        case S_FLUSH: {
            size_t n = min_sz(d->left, out_cap - op);
            if (n) memcpy((uint8_t *)out + op, d->text, n);
            d->text += n;
            d->left -= n;
            op += n;
            if (d->left) { st = AER_MORE; break; }
            if (d->hold) aer_unpack_drop(d->u);
            d->hold = 0;
            d->state = !d->b.last || d->ahead ? S_BLOCK : d->info.has_checksum ? S_SUM : S_DONE;
            break;
        }
        case S_SUM:
            if (ip == in_len) { st = AER_MORE; break; }
            d->head[d->have++] = src[ip++];
            if (d->have == 4) {
                uint32_t s = (uint32_t)XXH64_digest(&d->sum);
                for (int i = 0; i < 4; i++)
                    if (d->head[i] != (uint8_t)(s >> (8 * i))) st = AER_E_CHECKSUM;
                d->state = S_DONE;
            }
            break;
        default:
            *consumed = ip;
            *produced = op;
            return AER_OK;
        }
    }
    if (st < 0) d->err = st;
    *consumed = ip;
    *produced = op;
    return st;
}

aer_status aer_dec_finish(aer_dec *d) {
    if (d->err) return d->err;
    if (d->state != S_DONE) d->err = AER_E_TRUNCATED;
    return d->err;
}

aer_status aer_decode(void *dst, size_t dst_cap, size_t *dst_len, const void *src, size_t src_len,
                      size_t *consumed, const aer_limits *l) {
    aer_dec *d;
    aer_limits lim = *l;
    size_t used = 0, n = 0;
    *dst_len = 0;
    if (lim.max_output > dst_cap) lim.max_output = dst_cap;
    aer_status st = aer_dec_new(&d, &lim);
    if (st) return st;
    st = aer_dec_update(d, src, src_len, &used, dst, dst_cap, &n);
    if (st == AER_MORE) st = aer_dec_finish(d);
    aer_dec_free(d);
    if (consumed) *consumed = used;
    if (!st) *dst_len = n;
    return st;
}
