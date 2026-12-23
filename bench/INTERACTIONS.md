# Interaction matrix (section 2)

Question: which parts model the same redundancy, so that combining them gains less than the product of their separate gains, or loses?

**Setup.** dev-smoke, 6 files, 12,569,069 bytes. Every cell is a complete compressed file, decoded and compared; transforms are separately
inverted and compared. `bash bench/interactions.sh`, tables by `bash bench/interactions_table.sh`.

- Stages in front: `d512`, `d48` = long-range dedupe with minimum match 512 or 48 (bench/dedupe.c, worker G's anchors; match table included);
  `dig` = digit columns with prediction (lab `deltas`, `lanes enc 6`); `lane` = field-ordinal lanes with prediction (`lanes enc 2`); and
  `d512+dig`, `d48+dig` (dedupe first).
- Backends: `aerc -L 9` (LZ + Huffman), tuned `xz` (LZ + adaptive range coder), `bzip3`, `bsc` (BWT), `aerc -L 10`, `-L 11` (context mixing), `zstd -3` with and
  without `--long=27`, and `huff` (kanzi order-0 Huffman, no match model), the neutral reference.
- Inside one implementation (kanzi): stage none / LZX / BWT crossed with coder Huffman / CM / TPAQ.

**Measure.** For parts A and B, `I = S(A,B)·S(0) / (S(A)·S(B))`. I = 1 means independent gains multiply. I > 1 means shared redundancy.
The part *loses outright* when S(A,B) > S(B). For a stage T and backend B, S(0) and S(T) use `huff`.

## Predictions (committed before any cell was measured)

| # | Pair | Prediction |
|---|---|---|
| X1 | d512 × xz | Fully redundant: total within ±0.5% of xz alone |
| X2 | d48 × xz | Loses 1–5%: short copies cost more in a side table than as rep-aware matches |
| X3 | d512 × CM (L10, L11) | Within ±1% of the CM alone |
| X4 | d48 × CM L11 | Loses ≥3%: anchors remove bytes the mixer predicts almost for free and break its contexts |
| X5 | d512 × zstd -3 | Gains ≥10% on express.tar; with `--long=27` the remaining gain is <2% |
| X6 | dig × LZ (L9, xz) | Gains ≥5% on linux.log, loses on ghe-a and swesmith-a |
| X7 | dig × CM L10 | Loses ≥5% in total: the mixer already has a numeric-delta context, and moving digits away breaks its match model |
| X8 | lane × everything but huff | Loses in total for every backend |
| X9 | d512 × BWT | Loses 0–1% (blocks already cover whole files) |
| X10 | d48 × dig | I > 1 under xz |
| X11 | LZX × TPAQ, BWT × TPAQ | Each ≥5% larger than TPAQ alone |
| X12 | BWT × CM vs none × CM | BWT helps an order-0/1 CM by ≥3x, i.e. complementary, while I(BWT, TPAQ) is the largest in the kanzi block |
