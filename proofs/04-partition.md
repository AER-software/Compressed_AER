# 4. Block partition

## 4.1 DP

Candidate boundaries 0 = p_0 < ... < p_K = n. cost(i,j,m) is the full size in bytes of the block x[p_i..p_j)
in mode m: tag, raw_len, comp_len and payload.

    C[0] = 0,   C[j] = min over i < j and legal m of C[i] + cost(i,j,m)

**Hypothesis (H).** cost(i,j,m) depends only on x, i, j and m, not on how x[0..p_i) was divided or coded.

**Theorem 1.** Under (H), C[K] is the least total block size over all partitions and mode choices.
*Proof.* Induction on j. The last block of any division of x[0..p_j) starts at some p_i; by (H) its cost is
cost(i,j,m), and the blocks before it cost at least C[i]. Equality is attained by joining optimal pieces. ∎

The frame header and trailer do not depend on the partition once n is known, so minimizing C also minimizes the
frame.

## 4.2 When (H) holds in this format

| Block | (H) | Reason |
|---|---|---|
| RAW, RUN | yes | Local. |
| LZ, history shared across blocks | yes, with the conditions below | R and all tables restart in each block, and `lo` depends only on p_i, W and the last RESET. History is content, which does not depend on the partition. |
| CM with state kept across blocks | no | The model depends on which earlier blocks updated it. |

So sharing LZ history does not break the DP; sharing model state does. The LZ row needs:

- **RESET positions fixed in bytes.** `reset_blocks` in src/aer.c counts blocks, so with a variable partition
  the reset positions would depend on the partition. Either fix them in bytes or solve each reset segment
  separately.
- **A match finder whose result depends only on position.** If a fast mode skips insertions depending on the
  parse, the found matches depend on earlier decisions. The DP is then exact only for costs as measured.

**Counterexample for shared model state.** Take two blocks `abcabca`, modes RAW or S, where S is an adaptive
order-0 model that persists. Alone, S costs 9.74 bytes against 9 for RAW, so choosing each block independently
gives RAW, RAW = 18. Using S twice costs 16.98, because the first block pays to train the model (ideal code length
plus 3 bytes of overhead; `selection.c`).

For CM, either RESET at every candidate boundary and pay the relearning cost, or include "model trained through
p_i" in the state, or call the choice a heuristic.

## 4.3 Work

With K candidate intervals of g bytes and M modes there are M K(K+1)/2 edge evaluations. Evaluating an edge
encodes its bytes, so the encoder processes M g K(K+1)(K+2)/6 bytes: cubic in K, not quadratic. Limiting blocks to L
intervals gives at most M K L edges and M g K L(L+1)/2 bytes.

For 100 MiB with g = 64 KiB, K = 1600: unrestricted, 4.5e13 bytes per mode. With L = 16 (blocks up to 1 MiB) it is 136
times the input per mode. That exceeds the 120 s encode budget unless edge costs are estimated from
cached histograms, and with estimates the result is approximate.

## 4.4 Pruning

**Exact.**

- *P1.* A non-empty block costs at least 3 bytes. Skip the edge (i,j) when C[i] + 3 >= best[j] so far.
- *P2.* Pass the encoder a limit of best[j] - C[i] - 1 bytes including the header, and stop when it is exceeded. The
  edge cannot improve C[j]. This saves partial work on every losing edge.
- *P3.* For a known upper bound U on C[K], drop i if C[i] + 3 >= U and i < K.
- *P4.* Any proven lower bound LB(i,j) can replace 3 in P1. The order-0 entropy of the block is not one, since
  matches can beat it.

P1 is weak: it skipped 593 of 31200 edges in `selection.c`. P2 is the useful one.

**Heuristic, not proven or false.**

- *"C is non-decreasing, so drop i when C[i] >= C[j] for some j > i."* The premise is false. In `selection.c`
  the best cost of a 72-byte prefix is 35 bytes and that of the 80-byte prefix is 34. (Truncating a parse can
  change its symbols and enlarge the tables.) The pruning rule itself is unproven.
- *Limiting block length to L*: exact only for the restricted problem.
- *Greedy merging or splitting of neighbours*, and Knuth or Monge speedups. They need a quadrangle inequality,
  which has not been shown for these costs.
- *Entropy estimates in place of real sizes.*

Whatever the heuristic, comparing the final real size with the single-block and fixed-size partitions keeps the
result no worse than either.

Checks: `tests/math/selection.c`: DP and P1 against all 2048 partitions of 12 intervals on 400 inputs, with block costs
from an exact size function for this format (greedy parse, explicit offsets).
