# 3. Optimal parsing: what is exact and what is not

## 3.1 Model

A parse of x[0..n) is a list of sequences (run l >= 0, match m >= 3, distance d) followed by a final literal
run, which has no LL symbol. Fixed additive costs in bits: lit(c) per literal, cLL(l), cML(m), cOF(d), each
including extra bits. A match at p is legal when the bytes agree and d is inside the history.

The run cost is not additive per literal, so a graph with one edge per literal is wrong for this format.
The edges must be whole sequences.

    D[n] = 0
    D[i] = min( lit(i..n),  min over legal (l,m,d) of lit(i..i+l) + cLL(l) + cML(m) + cOF(d) + D[i+l+m] )

**Theorem 1.** D[i] is the least cost of any parse of x[i..n) that starts a new sequence at i.
*Proof.* Induction on the suffix length n-i. For i = n only the empty parse exists, cost 0. For i < n, a parse
is either one final run, of cost lit(i..n), or a first sequence followed by a parse of x[j..n), j = i+l+m > i. The
costs of the rest do not depend on the first sequence, because every cost is fixed and the legality of a match
depends only on x and its position. By induction the rest costs at least D[j], with equality achievable. ∎

**Cost.** With E[p] = min over (m,d) legal at p of cML(m) + cOF(d) + D[p+m], and L the prefix sums of lit,

    D[i] = min( L[n]-L[i],  min over l of (L[i+l]-L[i]) + cLL(l) + E[i+l] ).

cLL is constant on each bucket, so the inner minimum splits into at most 96 sliding-window minima of L[p] + E[p].
With monotone queues that is O(n * buckets) time, plus the time to compute E.

**Bits versus bytes.** With fixed tables, the four stream bodies and the extra field are each rounded up to a
byte. The total rounding is at most 5 * 7/8 = 4.375 bytes, and the lengths of the six
varints (nseq, nlit, four nbytes) can also differ. So the bit-optimal parse is within 4.375 bytes plus
the varint difference of the byte-optimal parse for the same tables, but is not always byte-optimal.

## 3.2 Assumptions that fail

**Greedy by longest match.** lit = 6, cLL = cML = 2, cOF = 8. For x = `aaabaaaaa`, greedy takes at position 4 the
longest match (d=4, m=3), then two literals: 4*6 + 12 + 2*6 = 48. One more literal first allows d=1, m=4:
5*6 + 12 = 42. For the same reason "longest length only" is a heuristic: D is not monotone in general, because
cLL and cML from a real code are not monotone.

**One state per position with recent distances.** Give offset values 0..2 a cost of 1. The cost of the
suffix now depends on R, so the step "the rest does not depend on the first sequence" is false.
Take x = `ababaaaaaba`:

- `ab` + match(d=2, m=3) reaches position 5 for 12 + 12 = 24 bits with R = (2,1,4). Then d=1 (repeat), m=3
  reaches position 8 for 29 bits with R = (1,2,4). Distance 8 was dropped, so the last three bytes need an
  explicit d=8: 41 bits in total.
- `ababa` as literals reaches 5 for 30 bits with R = (1,4,8). Repeat d=1, m=3 reaches 8 for 35 bits, still
  holding 8. Repeat d=8, m=3 finishes with 40 bits.

At position 8 the arrival that costs 6 bits more is the one on the optimal path. Keeping only the cheapest
arrival per position, a common practice, is approximate.

**Exact state.** With R in the state, (i, R0, R1, R2), Theorem 1 holds again with the same proof, since the
remaining cost depends only on the state. The number of reachable states can grow as n times the cube of the
number of distinct distances, so this is only for tiny oracles. Keeping the k cheapest arrivals with
different R is a heuristic that improves with k.

**Huffman tables.** cost(symbol) depends on the histogram of the whole parse, and the table itself costs bytes.
Costs are then not additive over edges, and no DP over positions applies.

**Adaptive probabilities.** The cost of an edge depends on all symbols coded before it. An exact state would
have to include the model state. Any DP with estimated prices is approximate.

## 3.3 Repricing

Iterate: from parse P_t take Huffman lengths c_t, and let P_{t+1} be an exact DP parse for c_t (offsets
explicit). Let body(P) be the total code and extra bits of P under its own Huffman codes.

**Theorem 2.** If symbols absent from P_t are forbidden in P_{t+1}, then body(P_{t+1}) <= body(P_t).
*Proof.* body(P_{t+1}) <= cost(P_{t+1}, c_t), because c_t is a prefix code for the symbols P_{t+1} uses and Huffman
codes are optimal. cost(P_{t+1}, c_t) <= cost(P_t, c_t), because the DP is exact and P_t is allowed. And
cost(P_t, c_t) = body(P_t). ∎

body is a non-negative integer, so it is constant after finitely many passes. Under a 12-bit limit the
argument needs an optimal length-limited code, or keeping the old code when the new one is worse.

What does not follow:

- *Total size is not monotone.* The table, nbytes and rounding are outside the prices. For
  `fcdcfgcdcfgfdcfgfegfegfegfdcfgfdgfegfegfdccfgfd` one pass lowers the body from 56 to 52 bits and raises the
  payload from 33 to 34 bytes.
- *With finite prices for absent symbols* the last equality becomes cost(P_t, c_t) >= body(P_t), and Theorem 2
  no longer applies. But without them the parser can never start using a new symbol.
- *A fixed point is not a global optimum* over parses and tables together.

**Rule for the encoder.** Compute the real payload size after every pass, keep the smallest, and stop at a
fixed number of passes or when the body no longer falls.

Checks: `tests/math/parsing.c` (both DPs against enumeration of every parse, 49146 inputs) and
`tests/math/selection.c` (Theorem 2 and the counterexample).
