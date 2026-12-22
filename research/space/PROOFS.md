# Proof notes (S1–S5)

Notation: samples x_i ∈ [0, 2^b), prediction p_i, residual e = x − p, mapped code u.

## 1. Rice length formula

For parameter k, sample u is written as q = ⌊u/2^k⌋ zeros, a one, then the k low bits of u.
That is q + 1 + k bits. Summing over a block of n samples:

    L(k) = n(1 + k) + Σ ⌊u_i / 2^k⌋.

The delimiter ends the unary part unambiguously and k is known, so each code is self-delimiting and
u = q·2^k + r is recovered exactly. `test_rice` compares L(k) with the bits written for all 65,536
blocks of four 4-bit codes and k = 0..4.

**Early exit.** Every term is non-negative, so once a partial sum reaches the incumbent the final sum
cannot be smaller. The tie break keeps the incumbent on equality (raw first, then the smallest k), so
stopping at `s >= stop` never changes the choice. The exhaustive size oracle, which has no early
exit, produces the same total size on every tested input.

**Accumulator.** n ≤ 64, 1+k ≤ 14 and u < 2^17 give L < 64·(14 + 2^17) < 2^24, held in 64 bits.

**Expansion.** Raw is always a candidate, so a block of m samples costs at most 4 + m·b bits. A zero
run costs 4 + 2⌊log2 r⌋ + 1 ≤ 4 + 8r bits for r blocks, which is also within 4 + m·b per block.
Total ≤ header (≤ 27 bytes) + ⌈(n·b + 4⌈n/J⌉)/8⌉, bounded above by `rice_bound`.

## 2. Residual maps

* **zigzag** u = 2e for e ≥ 0, −2e−1 for e < 0. Even and odd codes are disjoint, and each is
  injective, so the inverse is u/2 or −(u+1)/2 = −⌊u/2⌋−1. |e| < 2^b, so u < 2^(b+1).
* **wrap** first replaces e by its representative in [−2^(b−1), 2^(b−1)). x ≡ p + e (mod 2^b) has one
  solution in [0, 2^b), so x is recovered. u < 2^b.
* **bounded** with t = min(p, 2^b−1−p): for |e| ≤ t both signs are possible and use codes 0..2t.
  Beyond t only one sign is legal, and |e| = t+1, … takes codes 2t+1, …. The 2^b legal samples fill
  [0, 2^b) exactly.

All three are checked as bijections for every (p, x) at b = 1..8.

## 3. State agreement

The predictor is a pure function of `(cfg, x_0..x_{i−1})`. Induction on i: the header fixes the same
cfg on both sides. If the decoder holds x_0..x_{i−1} exactly, it computes the same p_i, reads the same
u_i (section 1), and section 2 gives x_i. Raw blocks store x directly, and zero-run blocks mean u = 0,
so prediction history stays identical through every mode. ∎

Mode choice depends on samples the decoder does not have yet, which is why it is transmitted.

## 4. Bounded decoding

* `count` is compared with the caller's limit before anything is written. The decoder allocates nothing.
* A unary read stops at the legal maximum quotient `map_max >> k`, or at the end of input.
* Every loop iteration writes at least one sample and at most `count` are written. A zero run longer
  than the remaining blocks is rejected.
* A code whose sample would fall outside [0, 2^b) is rejected.
* All input must be consumed and padding must be zero, so any strict prefix fails: the full stream
  needs a bit in its last byte. Tested for every truncation length of 18 configurations.

There is **no checksum**: most single-bit flips decode to different samples without an error (24,104
of 29,368 in the test). A container must supply integrity.

## 5. S2 text lanes and S3 LOCO: state agreement

**Lanes.** The input is an alternating sequence token, delimiter, token, …, with empty tokens
allowed, so it splits in exactly one way. The next lane depends only on the delimiters and tokens
already seen (field index, or a hash of the last token). By induction the decoder picks the same lane
and holds the same previous token. Markers are bytes 1–3, which are never token bytes, so a stored
token and a marker cannot be confused. A numeric delta is used only when both tokens have the same
length (≤ 18 digits, below 2^63), and that length restores leading zeros.
**Digit columns.** The skeleton keeps every position that held a digit, so the decoder rebuilds the
same column counts. Differences modulo 10 invert column by column.

**LOCO.** One routine serves both directions. Everything it reads before coding a sample lies to the
left or above, and is equal on both sides by induction. The state update uses only the coded residual
e, which both sides know. e = s·(x − p) reduced mod 2^b lies in [−2^(b−1), 2^(b−1)), so x is unique in
[0, 2^b). With n ≤ 64 before halving, a < 2^15·65 + 1024 < 2^22, so int32 is safe.

## 6. S4 wavelets: inverse composition and range

* **5/3, 9/7M.** Step 1 changes odd positions by a function of even ones; step 2 changes even
  positions by a function of odd ones. Subtracting the same function in the opposite order restores
  the input whatever the rounding. The mirror extension maps odd to odd and even to even positions, so
  this holds for every length ≥ 2. Length 1 is the identity.
* **ICER.** l = ⌊(a+b)/2⌋ and d = a − b give a = l + ⌊(d+1)/2⌋, b = a − d. The later correction to
  d[i] uses l and the *unmodified* d[i+1]. The inverse runs i downwards, so d[i+1] is already restored.
* **Two dimensions.** Each level inverts the column and row passes in reverse order.
* **Range.** Before every level all values must satisfy |v| ≤ M = 2^24, else the routine fails.
  For 9/7M, |s| ≤ 1.5M and |d| ≤ 3M after one inverse pass. The largest intermediate in the second pass
  is below 18·4.5M + 2·4.5M = 90M < 2^31. For ICER the first pass grows values to at most 2.5M, and the
  largest intermediate is 32·2.5M = 80M < 2^31. The LL prefix sum is checked at every step.
  Forward: the ICER low-pass is an average, so it never leaves the sample range (below 2^16), and its
  high-pass output is not transformed again along the same axis. For 9/7M the bound above also covers it.
  The range check was missing at first. Writing this proof exposed it, a UBSan test then reproduced
  the overflow, and the check fixed it. All 24 scenes were rerun after the fix and every size is unchanged.

## 7. S5 inter-band prediction

The prediction reads earlier samples of this band and complete earlier bands, all equal by induction,
and weights that depend on the same values. The mapped residual fills 0..2^b−1 as in section 2, with
the sign convention chosen by the parity of the prediction both sides hold.
**Overflow.** Weights are clamped to ±2^(Ω+2) ≤ 2^21 and |U| < 2^18. With at most 18 terms, |d| < 2^44.
The remaining terms of H are below 2^39. Weight updates shift U by at most 23 bits for the
configurations used (v_min ≥ −6), below 2^42. All fit int64.

## 8. Bounded decoding of S2–S5

Each output sample consumes at least one code. Golomb codes read at most 24 zeros plus 33 bits.
Runs cannot exceed the row, and lane output is capped by the caller. Reading past the end sets an
error. None of these streams has a checksum.
**Segment loss.** Independently coded strips share no state, so a destroyed strip cannot affect the
others. The test zeroes one of four strips: the other three (75% of samples) stay exact. The image as
a whole is then *not* recovered. This is a simulation, not flight data.
