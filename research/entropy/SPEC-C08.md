# Replacement wording for FORMAT.md section 6 (C-0.7 -> C-0.8)

Three things change: contexts that saw one symbol only count more and unseen ones nothing (6.8 step 1), a run predictor replaces the input X (6.7, 6.8),
and weight rows 0 and 2 are chosen differently (6.8 step 2). Everything not named here stays. `tests/entropy/spec.c` implements exactly this text.

**6.6, steps 4a and 4b.** Delete X: "R = 256 | ms << 5 | B, Q = 1, X = 0" becomes "R = 256 | ms << 5 | B, Q = 1" (twice), and
"Q = 2 + ((sf + 2816) >> 7), X = sf" becomes "Q = 2 + ((sf + 2816) >> 7)".

**6.7, first line.** "Inputs: q (or none), and R, Q, X, which are all 0 if there is no q." becomes "Inputs: q (or none), and R, Q, which are both 0 if there is no q."

**6.7, append at the end.**

> *Run predictor.* A table RT of 2^16 entries (byte, run 0..15, check 0..15), all 0. Before the first bit let
> t = mix(word * 0x2C1B3C6D + (c4 & 0xffff) * 0x297A2D39), e = RT[t >> 16], rb = e.byte, rn = e.run if e.check = (t & 15), else 0, and
> g = 0 if q is none, 1 if rb = q, 2 otherwise. After the last bit, with c the byte decoded, the entry becomes
> (c, min(rn + 1, 15) if rn > 0 and rb = c, else 1, t & 15).
>
> *Classes.* class(c) = 0 for byte 10; 1 for any other c <= 32; 2 for 0..9; 3 for a..z; 4 for A..Z; 5 for c >= 128; 6 for `"`, `'` and `_`; 7 for all others.
> Let k1, k2, k3 be the classes of the last byte, the one before it and the one before that (c4 & 255, (c4 >> 8) & 255, (c4 >> 16) & 255), and
>
>     E0 = 8*quoted + k1
>     E2 = 256*(2 <= k3 <= 5) + 32*k1 + 4*k2 + (ml > 0) + (ml > 11) + (ml > 31)
>
> with ml as it was in step 3 of 6.6, and a comparison counting as 1 if true, else 0.

**6.8, step 1.** Replace the inputs x[j] and x[N+1], and add the sentence before them:

> The bit is *run-expected* if rn > 0 and the bits already decoded are the leading bits of rb. Then nb is the next bit of rb,
> Y = RP[8*(16*g + rn) + b], a' = st(Y >> 16).
>
>     x[j] = 0                          if s[j] = 0
>            cl((5 * st(P[j])) >> 2)    if exactly one of n0, n1 of state s[j] is 0
>            st(P[j])                   otherwise,                                     j < N
>     x[N+1] = nb ? a' : -a'            if run-expected, else 0

(g here is the value from 6.7, not the mixer output of step 2; rename one of them if that is clearer. n0 and n1 are the two counts of a state in 6.2.)

**6.8, step 2.** Replace the rows W[0] and W[2]:

    W[0][256*E0 + c0]    W[1][8*(expected ? Q : 0) + b]    W[2][8*E2 + b]    W[3][8*(21*fs + seen) + b]    V[c0]

**6.8, step 5.** Append to the updates: `if run-expected: count(Y, y = nb)`

**6.9.** Row W: "4096 (16*256), 368 (46*8), 4096 (512*8), 672 (4*21*8) rows of N+4". Add the rows

| RT | 65536 | (0, 0, 0) |
| RP | 384 | 0xc0000000 |

**6.10.** The three check values (sums of sq and st, XXH64 of nx) do not change.

*Vector 1*, payload (cfg 0x10, thr 242), 35 bytes:

    10 f2 a3 a5 5e 3e 23 39 62 67 ce 97 d3 0a 17 68 94 09 4f 67 43 ae d2 83
    87 d8 ce f8 9d a3 68 4d bd 9a 63

*Vectors 2-5*, same content:

| cfg | payload bytes | XXH64 of the payload |
|---|--:|---|
| 0x02 | 1989 | 12b1e65ab879e203 |
| 0x12 | 2005 | cf32b66029e4e7d1 |
| 0x22 | 1973 | 57c3d1c2f0fd6de8 |
| 0x32 | 1943 | 2fbe73e7490c3e3e |

*Memory:* "10.1 MiB + 2^H + 2^(K+3) bytes, that is 10.2 MiB for S = 0, 58.1 for S = 8, 106.1 for S = 10 and 170.1 for S = 11"; with W = 2^27 and
S = 11: 298.1 MiB.
