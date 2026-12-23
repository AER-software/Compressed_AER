/* C API example: one-shot encode, then streaming decode with small buffers and limits.
   cc -std=c17 -Iinclude examples/api.c build/libaer.a -o build/api && build/api < file */
#include "aer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail(const char *what, aer_status st)
{
    fprintf(stderr, "%s: %s\n", what, aer_strerror(st));
    return 1;
}

int main(void)
{
    /* Read stdin whole. */
    size_t n = 0, cap = 1 << 16;
    unsigned char *src = malloc(cap);
    for (size_t r; src && (r = fread(src + n, 1, cap - n, stdin)) > 0;) {
        n += r;
        if (n == cap) {
            unsigned char *p = realloc(src, cap *= 2);
            if (!p) free(src);
            src = p;
        }
    }
    size_t bound = aer_compress_bound(n), len;
    unsigned char *frame = malloc(bound);
    if (!src || !frame) return fail("buffers", AER_E_NOMEM);

    aer_params p;
    aer_params_init(&p); /* level 10, checksum on */
    p.content_size = n;
    aer_status st = aer_encode(frame, bound, &len, src, n, &p);
    if (st != AER_OK) return fail("encode", st);

    /* Decode as if the frame came from a socket. Untrusted input: always set limits. */
    aer_limits l;
    aer_limits_init(&l);
    l.max_output = n;
    aer_dec *d;
    if ((st = aer_dec_new(&d, &l)) != AER_OK) return fail("decoder", st);
    size_t in = 0, out = 0;
    st = AER_MORE;
    while (st == AER_MORE) {
        unsigned char buf[4096];
        size_t used, made, chunk = len - in < 1000 ? len - in : 1000;
        st = aer_dec_update(d, frame + in, chunk, &used, buf, sizeof buf, &made);
        if (made > n - out || memcmp(src + out, buf, made)) return fail("content differs", AER_E_CORRUPT);
        in += used;
        out += made;
        if (st == AER_MORE && !used && !made) st = aer_dec_finish(d); /* no input left */
    }
    aer_dec_free(d);
    if (st != AER_OK || out != n) return fail("decode", st);
    printf("%zu -> %zu bytes, verified\n", n, len);
    free(src);
    free(frame);
    return 0;
}
