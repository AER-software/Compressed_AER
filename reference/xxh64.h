/* XXH64, written from the public xxHash specification. Deliberately not third_party/xxhash. */
#ifndef REF_XXH64_H
#define REF_XXH64_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static uint64_t xxh_rotl(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }

static uint64_t xxh_le(const uint8_t *p, int nbytes)
{
    uint64_t v = 0;
    for (int i = 0; i < nbytes; i++) v |= (uint64_t)p[i] << (8 * i);
    return v;
}

static uint64_t ref_xxh64(const uint8_t *p, size_t n, uint64_t seed)
{
    const uint64_t P1 = 0x9E3779B185EBCA87u, P2 = 0xC2B2AE3D27D4EB4Fu, P3 = 0x165667B19E3779F9u,
                   P4 = 0x85EBCA77C2B2AE63u, P5 = 0x27D4EB2F165667C5u;
    uint64_t h;
    size_t left = n;

    if (n >= 32) {
        uint64_t acc[4] = { seed + P1 + P2, seed + P2, seed, seed - P1 };
        for (; left >= 32; left -= 32)
            for (int i = 0; i < 4; i++, p += 8)
                acc[i] = xxh_rotl(acc[i] + xxh_le(p, 8) * P2, 31) * P1;
        h = xxh_rotl(acc[0], 1) + xxh_rotl(acc[1], 7) + xxh_rotl(acc[2], 12) + xxh_rotl(acc[3], 18);
        for (int i = 0; i < 4; i++)
            h = (h ^ (xxh_rotl(acc[i] * P2, 31) * P1)) * P1 + P4;
    } else {
        h = seed + P5;
    }
    h += (uint64_t)n;
    for (; left >= 8; left -= 8, p += 8)
        h = xxh_rotl(h ^ (xxh_rotl(xxh_le(p, 8) * P2, 31) * P1), 27) * P1 + P4;
    if (left >= 4) {
        h = xxh_rotl(h ^ (xxh_le(p, 4) * P1), 23) * P2 + P3;
        left -= 4;
        p += 4;
    }
    for (; left > 0; left--, p++)
        h = xxh_rotl(h ^ (*p * P5), 11) * P1;
    h = (h ^ (h >> 33)) * P2;
    h = (h ^ (h >> 29)) * P3;
    return h ^ (h >> 32);
}

/* Published seed-0 values; the four lengths together visit every branch above. Returns 1 if all match. */
static int ref_xxh64_ok(void)
{
    static const struct { const char *s; uint64_t h; } t[] = {
        { "", 0xEF46DB3751D8E999u },
        { "abc", 0x44BC2CF5AD770999u },
        { "Nobody inspects the spammish repetition", 0xFBCEA83C8A378BF1u },
        { "The quick brown fox jumps over the lazy dog", 0x0B242D361FDA71BCu },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (ref_xxh64((const uint8_t *)t[i].s, strlen(t[i].s), 0) != t[i].h) return 0;
    return 1;
}
#endif
