# 2. Reversibility, termination and bounded access

Each encoder step is a map from values to bytes, and each decoder step its left inverse. "Accepts" means the
decoder returns no error. All arithmetic is on unsigned integers; every width needed is stated.

## 2.1 Primitives

**Varint.** Every u64 has a unique base-128 expansion without a leading (last-written) zero digit, except 0
itself, written as one byte 00. The decoder rejects a final 00 after the first byte, and a tenth byte above
1 (9*7 = 63 bits precede it). So encoding is a bijection between u64 and accepted varints, and at most 10 bytes
are read. ∎

**Bucket code.** For v >= 16 let n = floor(log2 v) and k = n-2. Write v = (4 + q) 2^k + e with q in 0..3 and
0 <= e < 2^k; this is division with remainder, hence unique. The symbol is 16 + 4(n-4) + q. From a symbol s >= 16
the decoder recovers n = 4 + (s-16) div 4 and q = (s-16) mod 4, reads k bits for e, and rebuilds v. Symbols
below 16 are their own value. Consecutive buckets tile 0..2^31-1, and symbol 123 ends at 2^31-1. ∎

*Ranges.* A literal run before a match and a match length minus 3 are at most 2^24 - 3, so their symbols are
at most 95. A distance is at most W + raw_len - 3, so an offset value is at most 2^30 + 2^24 - 1, symbol
120. The limit 123 is therefore safe. Extra bits per sequence: at most 21 + 21 + 28 = 70 in valid data and
3*28 = 84 when all three symbols are 123, so one 64-bit accumulator must be refilled within a sequence.

**Canonical prefix code.** Let lengths l_s in 1..12 for used symbols satisfy sum 2^-l_s = 1. Order the symbols
by (l_s, s) and give symbol s the interval [a_s, a_s + 2^-l_s), where a_s is the sum of 2^-l over earlier
symbols. Earlier lengths are at most l_s, so a_s is a multiple of 2^-l_s, and its first l_s binary digits are
the codeword. The intervals tile [0,1). Hence no codeword is a prefix of another, and every infinite bit string
starts with exactly one codeword. Decoding never gets stuck and consumes at most 12 bits per symbol. ∎

Completeness is what makes the lookup table total. A single used symbol cannot satisfy the sum with
l >= 1, which is why mode 1 exists. The sum is checked exactly as sum 2^(12-l_s) = 4096; it is at most
256 * 2^11, so 32 bits are enough.

**Length table.** The decoder keeps a counter i of assigned lengths, starting at 0 and stopping at
maxsym + 1. Every nibble group assigns at least one length, so at most 256 groups and 129 bytes are read. The
table encoding is not unique (runs are optional); only decode(encode(l)) = l is needed, and it holds because
each group appends exactly the lengths it was made from.

**Bit fields.** Writing bits LSB first and reading them in the same order is the identity on bit strings. The
reader knows how many bits it consumed, T. The conditions 8(nbytes-1) < T <= 8 nbytes and zero padding make the
byte string a function of the bit string.

A reader may prefetch, but must behave as if bits past the end were an error: feed zeros past the end, count the
consumed bits, and reject when T > 8 nbytes. This is safe because the number of symbols is bounded beforehand
(2.3), so the loop ends regardless of content.

## 2.2 Overlap copy

**Lemma 1.** Let bytes before p be known, 1 <= d <= p, and run x[p+i] := x[p+i-d] for i = 0,1,..,m-1 in this
order. Then x[p+i] = x[p-d + (i mod d)] for all i < m.
*Proof.* For i < d the source p+i-d is below p. For i >= d it is p+(i-d), already written, and by induction equals
x[p-d + ((i-d) mod d)]. ∎

**Lemma 2.** If the original data satisfies x[p+i] = x[p+i-d] for all i < m, and the decoder has reproduced
everything before p, then the copy reproduces x[p..p+m).
*Proof.* Induction on i; each source is either before p or already reproduced. ∎

A single block copy (memcpy or memmove) equals this loop only when m <= d. Wide copies are correct only if
each step moves at most d bytes, or after the pattern has been extended to a period of at least the step size.
`primitives.c` checks both directions for d <= 12, m <= 40.

## 2.3 LZ block

Encoder input: x[start..end), history from `lo`, and a parse: literal runs, matches satisfying Lemma 2 with
p - d >= lo and m >= 3, and a final literal run.

**State agreement.** Both sides start each block with R = (1,4,8). The next R is a function of (R, v) only, so
after the same prefix of offset values both hold the same R. The encoder picks v so that resolve(R, v) = d: v = d+2
always works, and v in 0..2 whenever R_v = d. Duplicates in R are harmless, because the function remains
the same on both sides.

**Theorem 1.** decode(encode(x)) = x on [start, end).
*Proof.* The payload is nseq, nlit, four streams, then extra bits. The two varints parse uniquely. Each
stream's byte length follows from its count and own header (mode 0: 1+count, mode 1: 2, mode 2: table, nbytes
and nbytes more; 0 when count = 0), so the boundaries are found without decoding symbols. The extra field is
the rest. By 2.1 every symbol and extra field is recovered. By induction on sequences, the decoder is at the same
position with the same R and the same number of used literals; it copies the same literals, resolves the
same d, and Lemma 2 gives the match. The tail copies the remaining literals. ∎

**Theorem 2 (corrupt input).** With the checks below, decoding any payload terminates, writes only in
[start, end), and reads only the payload and [lo, position).

1. nlit <= raw_len and nseq <= (raw_len - nlit)/3, before reading streams.
2. Each sequence: LL <= literals left, LL <= end - pos, then d <= pos - lo, then ML <= end - pos. All by
   comparing with a remaining amount, never by adding first: pos + LL + ML can exceed 2^32.
3. At the end: the literals left equal end - pos, and all streams and the extra field end exactly.

*Proof.* nseq bounds the outer loop; LL and ML are bounded by end - pos, which never increases. The checks
precede each access. d >= 1 holds because initial R are positive and v >= 3 gives v-2 >= 1. ∎

Work is O(raw_len + comp_len) plus the four decode tables. With full 2^12-entry tables this is 16384 writes
even for a payload near 22 bytes. A table of 2^(largest length used) entries avoids that.

## 2.4 Other blocks and the frame

RAW is the identity. RUN maps (byte, raw_len) to a constant string and is inverted by it.

**Theorem 3.** For every finite byte string x, decoding its frame yields x, and the decoder stops.
*Proof.* Header fields are fixed-size or varints, so they parse uniquely. Assume the first i blocks were
reproduced. The next tag, raw_len and comp_len give the decoder the same block type, start and end as the encoder.
`lo` is the maximum of the last RESET position and start - W, a function of data both sides have, so the
encoder's matches are legal for the decoder. By 2.3 or the identities above the block is reproduced. Every
block that is not the final one yields at least one byte, so a frame of n bytes has at most n+1 blocks, and LAST
ends it. The empty input is one RAW block with LAST and raw_len 0. ∎

**Checksum.** It plays no part in reversibility. It detects accidental damage with failure probability about
2^-32 under random errors, and is not a proof of equality or a defence against an adversary.

**Decoding work on hostile frames.** The cheapest output is a RUN block: 6 bytes give 2^24, about 2.8 million to
one. No format limit prevents this without harming legitimate runs, so `max_output` is the only bound, and it
must be checked from raw_len before writing.

**Memory.** Positions fit in 31 bits if the buffer is below 2^31. src/aer.c holds at most
W + max(W/4, Bmax) <= 1.25 * 2^30.

Checks: `tests/math/primitives.c`.
