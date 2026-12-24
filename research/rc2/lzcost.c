/* R05: ideal code length of LZ sequences under adaptive nibble models whose contexts come only from the token stream of the same segment.
   usage: lzcost SEG_KIB FILE.aer RAWFILE ...   (.aer files of level 1 to 9; their parse is taken as it is)
   Per segment the cheaper of two literal modes is priced: the byte, or its difference to the byte at the latest distance (that byte is
   needed only when copying, not when decoding tokens). */
#include "lz/lz.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
typedef struct { uint32_t pos, ll, ml, d; } Seq; static Seq *sq; static size_t ns, cap; static uint32_t base_pos, pend;
static uint32_t hook(uint32_t pos, uint32_t ll, uint32_t ml, uint32_t r[3], uint32_t v) { uint32_t d = lz_use_offset(r, v); if (ns == cap) sq = realloc(sq, (cap = cap * 2 + 1024) * sizeof *sq);
    pos += base_pos; ll += pos - pend; pos = pend; sq[ns++] = (Seq){pos, ll, ml, d}; pend = pos + ll + ml; return d; }
#define lz_use_offset(r, v) hook(pos, ll, ml, r, v)
#define aer_lz_decode x_lz_decode
#include "lz/decode.c"
#undef lz_use_offset
typedef struct { uint16_t p[16], c; } Nib; static float lg[32769]; static double nbits; static uint64_t nibs; static double part[8]; static int cur;
#define FL 12
static void up(Nib *m, unsigned s, int rate) { int r = m->c + 1 < rate ? m->c + 1 : rate; if (m->c < 99) m->c++; for (unsigned i = 0; i < 16; i++) { int t = i == s ? 32768 - 15 * FL : FL; m->p[i] += (t - m->p[i]) >> r; } }
static void code(Nib *a, int ra, Nib *b, int rb, unsigned s) { unsigned p = (a->p[s] + b->p[s]) / 2u; double c = 15 - lg[p < 1 ? 1 : p]; nbits += c; part[cur] += c; nibs++; up(a, s, ra); up(b, s, rb); }
static void raw(unsigned n) { nbits += n; part[7] += n; }
static struct M { Nib la[260][1], lb[4][16], lla[260][16], llb[16][16][4], L1[4][16], L2[16][3], Lx[16][8][2], O1[2][16][16], O2[16][16], OE[40][2], OA[40], OL[16], M1[8][16], M2[4][16], Mx[16][8][2]; } M, M0;
static unsigned lcl(uint32_t v) { return v < 12 ? v : v < 28 ? 12 : v < 284 ? 13 : v < 65820 ? 14 : 15; }
static void big(Nib x[16][8][2], unsigned c, uint32_t v) { if (c < 12) return; uint32_t w = v - (c == 12 ? 12 : c == 13 ? 28 : c == 14 ? 284 : 65820); int k = c == 12 ? 1 : c == 13 ? 2 : c == 14 ? 4 : 6; while (k--) code(&x[c][k][0], 5, &x[c][k][1], 7, w >> 4 * k & 15); }
static double seg(const uint8_t *x, uint32_t s, uint32_t e, size_t *si, int sub) { /* sequences that start in s..e; a match may be cut at e */
    M = M0; nbits = 0; uint32_t rep[3] = {1, 4, 8}, p = s; size_t i = *si; unsigned pm = 0, po = 3; 
    while (p < e) { Seq q = i < ns ? sq[i] : (Seq){p, e - p, 0, 0}; uint32_t litend = q.pos + q.ll, end = litend + q.ml; if (litend > e) litend = e; uint32_t ll = litend > p ? litend - p : 0, from = p > litend ? p : litend, ml = (end > e ? e : end) - from; if (from + ml > e) ml = 0;
        unsigned lc = lcl(ll); cur = 0; code(&M.L1[po][pm], 5, &M.L2[pm][0], 7, lc); big(M.Lx, lc, ll);
        cur = 1; unsigned prev = 256 + (pm > 5) + 2 * (po > 2); for (uint32_t k = 0; k < ll; k++, p++) { unsigned c = x[p], full = c; if (sub) c = (uint8_t)(c - (p >= rep[0] ? x[p - rep[0]] : 0)); unsigned h = c >> 4; code(&M.la[prev][0], 5, &M.lb[p & 3][prev > 255 ? 15 : prev >> 4], 7, h); code(&M.lla[prev][h], 5, &M.llb[h][prev > 255 ? 15 : prev >> 4][p & 3], 7, c & 15); prev = c; (void)full; }
        if (p >= e || !ml) { if (end <= e) i++; break; }
        cur = 2; unsigned o; uint32_t d = q.d; if (d == rep[0]) o = 0; else if (d == rep[1]) { o = 1; rep[1] = rep[0]; } else if (d == rep[2]) { o = 2; rep[2] = rep[1]; rep[1] = rep[0]; } else { o = 3; rep[2] = rep[1]; rep[1] = rep[0]; } rep[0] = d;
        unsigned mc = lcl(ml - 2 < ml ? ml - 2 : 0), oc = o; unsigned lb = 0; if (o == 3) { lb = 31 - __builtin_clz(d); oc = 3 + (lb < 12 ? lb / 2 : lb - 6 < 13 ? lb - 6 : 12); if (oc > 15) oc = 15; }
        code(&M.O1[ll > 0][po * 4 % 16 + (ll > 0 ? lc > 2 : pm > 5)], 5, &M.O2[pm], 7, oc);
        if (o == 3) { cur = 3; if (lb < 12 || oc == 15) code(&M.OL[oc], 5, &M.OL[oc], 7, lb < 12 ? lb & 1 : lb & 15); uint32_t r = d - (1u << lb); if (lb <= 4) { if (lb) code(&M.OE[lb][0], 5, &M.OE[lb][1], 7, r); } else { code(&M.OE[lb][0], 5, &M.OE[lb][1], 7, r >> (lb - 4)); if (lb >= 8) { raw(lb - 8); code(&M.OA[lb], 5, &M.OA[lb], 7, r & 15); } else raw(lb - 4); } }
        cur = 4; code(&M.M1[o == 3 ? 3 + (lb > 8) + (lb > 12) + (lb > 16) + (lb > 20) : o][lc], 5, &M.M2[ll > 0][pm], 7, mc); big(M.Mx, mc, ml - 2);
        pm = mc; po = o; p = from + ml; if (end <= e) i++; else break; }
    *si = i; return nbits + 64;
}
int main(int ac, char **av) {
    for (int i = 1; i <= 32768; i++) lg[i] = log2f((float)i); for (size_t i = 0; i < sizeof M0 / sizeof(Nib); i++) for (int k = 0; k < 16; k++) ((Nib *)&M0)[i].p[k] = 2048;
    double all = 0; uint64_t tb = 0, tn = 0, tseq = 0; uint32_t SG = (uint32_t)atoi(av[1]) << 10;
    for (int a = 2; a + 1 < ac; a += 2) { FILE *f = fopen(av[a], "rb"); fseek(f, 0, SEEK_END); size_t zn = (size_t)ftell(f); rewind(f); uint8_t *z = malloc(zn + 8); if (fread(z, 1, zn, f) != zn) return 1; fclose(f); f = fopen(av[a + 1], "rb"); fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f); uint8_t *x = malloc(n + 64), *o = malloc(n + 64); if (fread(x, 1, n, f) != n) return 1; fclose(f);
        aer_frame_info fi; aer_block_info b; ns = 0; pend = 0; base_pos = 0; if (aer_read_frame_info(z, zn, &fi)) return 1; size_t at = fi.header_size; uint32_t p = 0;
        do { if (aer_read_block_info(z + at, zn - at, &b)) return 1; at += b.header_size; if (b.type == 2) { if (x_lz_decode(z + at, b.payload_len, o, 0, p, p + b.raw_len)) { puts("bad"); return 1; } } else { if (b.type == 1) { uint32_t r[3] = {1, 4, 8}; hook(p, 1, b.raw_len - 1, r, 0); } memcpy(o + p, x + p, b.raw_len); } p += b.raw_len; at += b.payload_len; } while (!b.last);
        if (p != n || memcmp(o, x, n)) { puts("mismatch"); return 1; }
        uint32_t S = SG; double t = 0; size_t si = 0; int subs = 0, segs = 0; for (uint32_t s = 0; s < n; s += S) { uint32_t e = s + S < n ? s + S : (uint32_t)n; size_t i0 = si, i1 = si; double keep[8]; memcpy(keep, part, sizeof part); double u = seg(x, s, e, &i0, 0); double v = seg(x, s, e, &i1, 1); si = i0; t += u < v ? u : v; subs += v < u; segs++; }
        printf("%s,%zu,%.0f,%zu,%d/%d\n", strrchr(av[a + 1], '/') + 1, n, t / 8, zn, subs, segs); fflush(stdout); all += t / 8; tb += n; tseq += ns; free(z); free(x); free(o); }
    printf("TOTAL,%llu,%.0f nibbles/byte %.3f seqs %llu; LL %.0f lit %.0f of %.0f offs %.0f ml %.0f raw %.0f KB (both modes)\n", (unsigned long long)tb, all, (double)nibs / 2 / tb, (unsigned long long)tseq, part[0] / 8e3, part[1] / 8e3, part[2] / 8e3, part[3] / 8e3, part[4] / 8e3, part[7] / 8e3); return 0;
}
