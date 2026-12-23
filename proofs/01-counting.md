# 1. Counting bound and worst-case expansion

Notation: `v(k)` is the number of bytes of the minimal varint of k, so v(k) = 1 for k < 2^7, 2 for k < 2^14,
3 for k < 2^21, 4 for k < 2^28, and at most 10 for a 64-bit value. |s| is a length in bytes.

## 1.1 Counting bound

**Assumptions.** One fixed decoder D. The compressed file is delimited from outside (its length is known).
D(E(x)) = x for every x in the domain, so E is injective.

**Theorem 1.** For 1 <= k <= n, at most 2^(n-k+1) - 1 strings of n bits have an encoding of at most n-k bits.
*Proof.* There are sum_{i=0}^{n-k} 2^i = 2^(n-k+1) - 1 bit strings of length at most n-k, and E is
injective. ∎

With k = 1 this is 2^n - 1 < 2^n, so at least one n-bit string does not shrink. In whole bytes: at most
(256^(n-k+1) - 1)/255 of the 256^n strings of n bytes save k bytes or more, a fraction below
(256/255) * 256^-k.

**Theorem 2 (self-delimiting frames).** Let F(x) be any set of frames, one for each byte string x of any
length, that the decoder accepts and maps back to x. Then sum_x 256^-|F(x)| <= 1.
*Proof.* The decoder finds the end of a frame from the frame itself (LAST, then the checksum if flagged). If
F(x) were a proper prefix of F(y), the decoder would stop on F(y) after |F(x)| bytes and return x, a
contradiction for x != y. The set is prefix-free, so Kraft's inequality applies. ∎

**Corollary.** Let o(n) = max over |x| = n of |F(x)| - n. Then sum_n 256^-o(n) <= 1, so o(n) >= 1 for every
n >= 0 when more than one length is supported, and o(n) cannot stay bounded: some overhead that grows with n
(at least about log_256 n infinitely often) is unavoidable for a self-delimiting format. The raw_len and size
varints are this cost.
*Proof.* There are 256^n strings of length n, each contributing at least 256^-(n+o(n)). A term with o(n) <= 0
is already at least 1. If o(n) <= c for all n the sum diverges. ∎

What this does not say: nothing here bounds the ratio on a particular file or source, and the
empirical order-0 entropy of a file is not a lower bound for coders that use matches or contexts.

## 1.2 Expansion theorem for this frame

Let the encoder split x, |x| = n, into K blocks of raw lengths n_1..n_K, sum n_i = n, each n_i <= 2^24, and
n_i >= 1 except possibly the last.

**Encoder rule (R).** A type 2 or 3 payload of c bytes is used only if c + v(c) <= n_i. Otherwise the block
is RAW or RUN. (FORMAT.md 0.3 asks for the slightly stricter c + v(c) < n_i, which implies (R).)

**Theorem 3.** Under (R), |F(x)| <= n + 7 + s + t + K + sum v(n_i) <= n + 21 + 5K, where s is v(n) if SIZE
is present and 0 otherwise, and t is 4 if CHECKSUM is present and 0 otherwise.
*Proof.* Header: 4 + 1 + 1 + s + 1 = 7 + s, with s <= 10. Trailer: t <= 4. A block costs 1 + v(n_i) + p_i,
where p_i = n_i (RAW), 1 <= n_i (RUN, which needs n_i >= 1), or v(c) + c <= n_i (rule R). Since
n_i <= 2^24 < 2^28, v(n_i) <= 4. Summing gives the claim. ∎

**Corollary (fixed block size b).** If all blocks except the last non-empty one hold exactly b bytes, with
at most one empty final block, then K <= ceil(n/b) + 1 and |F(x)| <= n + 21 + 5(ceil(n/b) + 1).

Two conditions are necessary:

- *Rule R cannot be weakened to c < n_i*, the decoder's validity condition. With n_i = 2^24 and c = n_i - 1
  the block costs 1 + 4 + 4 + n_i - 1 = n_i + 8, over the allowed n_i + 5 (checked in `primitives.c`). The
  format accepts such blocks; the encoder must not produce them.
- *The corollary needs full blocks.* With variable partitions (04-partition.md) use the version with K.

**Encoder defaults in src/aer.c** (checksum on; SIZE only when n > block). Blocks are min(W, 2^20) at levels 10 and 11, else
min(W, 2^18). A one-block frame is at most n + 12 + v(n), so the empty file takes 13 bytes. With RAW blocks
throughout, the overhead is 11 + v(n) plus 4 bytes per full block: about 4 parts per million at level 10 and 15 at the
LZ levels.

**LZ splits.** The LZ optimal parser may cut a block at multiples of 4096 from its region start. A region is min(W, 2^18)
bytes unless input ends, so every block except the last holds at least min(W, 4096) >= 1024 bytes. Cuts use
estimated costs, so a split may turn out to be a loss, up to 3 bytes per 4096 if all pieces are RAW.

**aer_compress_bound(n)** = n + 21 + 5 (floor(n/1024) + 2), for the default block size. All blocks but the last hold at least
1024 bytes, so K <= floor(n/1024) + 1, and Theorem 3 gives the bound. It does not cover a caller's smaller block_size.

Checks: `tests/math/primitives.c`, function `expansion`.
