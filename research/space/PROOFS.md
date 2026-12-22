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
