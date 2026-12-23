/* Reference decoder in process, in its own translation unit so that no name can clash with src/. */
#define AER_REF_NO_MAIN
#include "../reference/aer_ref.c"
#include "ref_shim.h"

int ref_decode(const uint8_t *src, size_t n, uint64_t limit, uint8_t **out, size_t *out_n, size_t *used)
{
    static int ready;
    if (!ready && !self_check()) abort();
    ready = 1;
    input in = { src, n, 0 };
    bytes o = { 0 };
    err e = decode_frame(&in, limit, &o);
    *out = o.p; *out_n = o.n; *used = in.pos;
    return e == OK ? 0 : e == TRUNCATED ? -1 : e == CORRUPT ? -2 : e == CHECKSUM ? -3 : e == UNSUPPORTED ? -4 :
           e == OUTPUT_LIMIT ? -5 : e == NOMEM ? -7 : -100 - (int)e;
}
