# Replacement wording for FORMAT.md section 6 (C-0.6 -> C-0.7)

Three rules change. Everything not named here stays. `tests/entropy/spec.c` implements exactly this text.

**6.6, state line.** Replace "recent misses ms (0..7), hits cool;" by
"recent misses ms (0..7), hits cool, bytes left for realignment rl (0..24);".

**6.6, step 2.** Append after "If n >= least and n > ml: mp = P, ml = n, ms = 0.":

> Then, if rl > 0: set rl = rl - 1, and after that, if ml < 4 and mp != 0, *realign*:
>
> 1. If mp - L < 36 (modulo 2^32) or A - mp <= 32, do nothing.
> 2. Otherwise let same(P, m) be the largest n <= m such that at(A-i) = at(P-i) for i = 1..n and all P-i are visible. For d = 1, 2, ..., 32 in this
>    order look at P = mp + d and then at P = mp - d. At the first P with same(P, 4) = 4: mp = P, ml = same(P, 32), ms = 2, and stop. If there is none, nothing changes.
>
> cool does not change. Step 3 uses the new mp, ml and ms; deep keeps its value from step 1.

**6.6, step 5.** Replace the `else` line by

    else:    if ml >= 6: rl = 24;   ml = 0;  cool = 16;  ms = min(ms + 1, 7)

(ml is the length before it is cleared. A miss in deep mode counts as well.)

**6.7, table of models.** Replace the rows of models 1 and 2:

| 1 | 0, 1, 3, 6, 8, 9, 10, 12 | 8 |
| 2 | 0, 1, 3, 4, 6, 7, 8, 9, 10, 12, 13, 17 | 12 |

The rule for the second nibble is unchanged (own line for i < 4, and for all i if M = 3).

**6.8, step 3.** Replace by

> **3.** One map of rows of 45 values, interpolated: row A2[E << 8 | c0], where E = (q + 1) & 255 if expected, else 0.
> With t = g + 2816, i = t >> 7, f = t & 127:
>
>     p2 = (row[i] * (128 - f) + row[i+1] * f) >> 7
>     p = (pf + 3*p2 + 2) >> 2

**6.8, step 5.** Replace the first three lines of the updates by

    if abs((y << 16) - pf) > 1024:
        train(x, row k, (((y << 16) - sq(o[k])) * rate) >> 5), k = 0..3
        train(o, V[c0], (((y << 16) - pf) * 2) >> 5)
    shift(row[i + (f >> 6)], y, 6) in A2

(The rate still depends on T, which counts every mixed byte. The slots, SM, O1, MB and A2 are updated for every bit.)

**6.9.** State line: add rl to the values that start at 0. Table: the row "A1, A2" becomes "A2".

**6.10.** Work per byte: "128 byte comparisons in `try`" becomes "128 byte comparisons in `try` and 288 in realignment".

*Vector 1*, payload (cfg 0x10, thr 242), 35 bytes:

    10 f2 a3 ee ef 5f 46 4d e2 5c 81 0e 22 8c 29 90 2a d8 dc d5 60 fe 13 15
    58 82 af 20 8a 66 11 29 cc ce 86

*Vectors 2-5*, same content:

| cfg | payload bytes | XXH64 of the payload |
|---|--:|---|
| 0x02 | 1931 | 73e14d66f1ac8f2a |
| 0x12 | 1935 | 3f9b14106035f37e |
| 0x22 | 1927 | 0f31a4530a555854 |
| 0x32 | 1917 | 47855502e46dbf27 |

The other check values (sums of sq and st, XXH64 of nx) do not change.

*Memory:* "9.6 MiB + 2^H + 2^(K+3) bytes, that is 9.8 MiB for S = 0, 57.6 for S = 8, 105.6 for S = 10 and 169.6 for S = 11"; with W = 2^27 and S = 11: 297.6 MiB.
