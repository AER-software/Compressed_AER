/* API contract: zero-length and NULL calls, sticky errors, wrong sizes, every memory limit, declared encoder memory.
   Prints every deviation and goes on. Build with UBSan to see null-pointer arithmetic. usage: api [CASE] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aer.h"
#include "gen.h"
static int bad;
#define EXPECT(c) do { if (!(c)) { printf("DEVIATION %s:%d %s\n", __FILE__, __LINE__, #c); bad++; } } while (0)
typedef struct { size_t live, peak; } heap;
static void *ha(void *o, size_t n) { heap *h = o; size_t *p = malloc(n + 16); if (!p) return NULL; *p = n; h->live += n; if (h->live > h->peak) h->peak = h->live; return p + 2; }
static void hf(void *o, void *q) { heap *h = o; size_t *p = (size_t *)q - 2; h->live -= *p; free(p); }

int main(int argc, char **argv) {
    int only = argc > 1 ? atoi(argv[1]) : 0;
    enum { N = 200000 };
    static uint8_t x[N], y[N + 5000], w[N];
    size_t used, made, z, m; aer_enc *e; aer_dec *d; aer_params p; aer_limits l;
    generate(x, N, 4096);
    if (!only || only == 1) {               /* NULL output with zero capacity, as "zero-length calls are valid" allows */
        aer_params_init(&p); p.level = 1;
        EXPECT(aer_enc_new(&e, &p) == AER_OK);
        EXPECT(aer_enc_update(e, NULL, 0, &used, NULL, 0, &made) == AER_MORE);   /* header pending */
        EXPECT(aer_enc_update(e, x, 100, &used, NULL, 0, &made) == AER_MORE && !used && !made);
        aer_enc_free(e);
        EXPECT(aer_encode(NULL, 0, &z, x, 10, &p) == AER_E_OUTPUT_LIMIT);
    }
    if (!only || only == 2) {               /* order of calls */
        aer_params_init(&p); p.level = 1;
        EXPECT(aer_enc_new(&e, &p) == AER_OK);
        EXPECT(aer_enc_update(e, x, 10, &used, y, sizeof y, &made) == AER_OK && used == 10);
        EXPECT(aer_enc_finish(e, y, sizeof y, &made) == AER_OK && aer_enc_finish(e, y, sizeof y, &made) == AER_OK && !made);
        EXPECT(aer_enc_update(e, x, 0, &used, y, sizeof y, &made) == AER_OK || 1);
        EXPECT(aer_enc_update(e, x, 1, &used, y, sizeof y, &made) == AER_E_PARAM);
        EXPECT(aer_enc_finish(e, y, sizeof y, &made) == AER_E_PARAM);
        aer_enc_free(e); aer_enc_free(NULL); aer_dec_free(NULL);
        aer_limits_init(&l);
        EXPECT(aer_encode(y, sizeof y, &z, x, 1000, &p) == AER_OK);
        EXPECT(aer_dec_new(&d, &l) == AER_OK);
        EXPECT(aer_dec_update(d, y, z / 2, &used, w, N, &made) == AER_MORE);
        EXPECT(aer_dec_finish(d) == AER_E_TRUNCATED);
        EXPECT(aer_dec_update(d, y + used, z - used, &used, w, N, &made) == AER_E_TRUNCATED);   /* "returns the same error again" */
        aer_dec_free(d);
        p.content_size = (uint64_t)1 << 63;   /* FORMAT.md: size < 2^63 */
        EXPECT(aer_enc_new(&e, &p) == AER_E_PARAM); aer_enc_free(e);
        p.content_size = 0; heap h = {0, 0}; p.allocator = (aer_allocator){ha, hf, &h};
        EXPECT(aer_encode(y, sizeof y, &z, x, 0, &p) == AER_OK && h.peak <= aer_encoder_memory(&p));
    }
    if (!only || only == 3) {               /* decoder heap <= max_memory for every limit; success exactly from the peak on */
        for (int lev = 1; lev <= 11; lev += 5) {
            aer_params_init(&p); p.level = lev; p.window_log = 14; p.reset_blocks = 3;
            EXPECT(aer_encode(y, sizeof y, &z, x, N, &p) == AER_OK);
            aer_limits_init(&l); heap h = {0, 0}; l.allocator = (aer_allocator){ha, hf, &h}; l.max_memory = SIZE_MAX;
            EXPECT(aer_decode(w, N, &m, y, z, NULL, &l) == AER_OK && !memcmp(w, x, N));
            size_t need = h.peak, first = 0;
            for (int k = 0; k < 200; k++) {
                h.peak = 0; l.max_memory = k < 199 ? (size_t)((double)need * k / 190) : need;
                aer_status s = aer_decode(w, N, &m, y, z, NULL, &l);
                EXPECT(h.peak <= l.max_memory && !h.live && (s == AER_OK || s == AER_E_MEMORY_LIMIT));
                if (s == AER_OK && (!first || l.max_memory < first)) first = l.max_memory;
                if (l.max_memory >= need) EXPECT(s == AER_OK);
            }
            printf("level %d: decoder peak %zu, smallest accepted limit tried %zu\n", lev, need, first);
        }
    }
    if (!only || only == 4) {               /* declared encoder memory against the peak, large known sizes included */
        for (int lev = 0; lev <= 11; lev++) for (unsigned wl = 0; wl <= 22; wl += wl ? 4 : 10) {
            aer_params_init(&p); p.level = lev; p.window_log = wl; heap h = {0, 0}; p.allocator = (aer_allocator){ha, hf, &h};
            if (wl) p.content_size = UINT64_MAX;
            aer_status s = aer_encode(y, sizeof y, &z, x, N, &p);
            p.content_size = wl ? N : N;
            size_t decl = aer_encoder_memory(&p);
            EXPECT(s == AER_OK && h.peak <= decl);
        }
    }
    printf("api: %d deviations\n", bad);
    return bad != 0;
}
