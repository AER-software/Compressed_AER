# Interaction matrix (section 2)

Question: which parts model the same redundancy, so that combining them gains less than the product of their separate gains, or loses?

**Setup.** dev-smoke, 6 files, 12,569,069 bytes. Every cell is a complete compressed file, decoded and compared; transforms are separately
inverted and compared. `nice -n 20 taskpolicy -b bash bench/interactions.sh`, tables by `bash bench/interactions_table.sh`.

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

## Verdicts

aerc revision 06261d9. Failed predictions stay above as written.

| # | Verdict | Measured (total unless stated) |
|---|---|---|
| X1 | Held | -0.1% |
| X2 | **Failed**, worse than predicted | +8.2% |
| X3 | **Failed narrowly** | L10 +1.01%, L11 +0.73%; express alone +6.6% and +4.3% |
| X4 | Held | +20.7% |
| X5 | Held | express -21.0%; with `--long` -0.6% |
| X6 | **Failed in part** | linux.log -25% (L9), -14% (xz); ghe-a loses 8–10%; but swesmith-a *gains* 7% and 4% |
| X7 | Held | +7.7% |
| X8 | Held | +23% to +41%; only linux.log gains, and only under zstd, L9 and BWT |
| X9 | **Failed** | bzip3 -0.4%, bsc -2.5% (express -14%): dedupe helps BWT slightly |
| X10 | **Failed** | I = 0.999: dedupe and digit columns are independent under xz |
| X11 | Held | LZX +42%, BWT +49% over TPAQ alone |
| X12 | **Half failed** | BWT makes the order-0/1 CM 3.6x smaller; but LZX has the larger I with TPAQ (7.7 against 7.3) |

## Where parts model the same redundancy

1. **Match model and mixer.** The strongest overlap measured. LZX or BWT is worth 4.9–5.4x in front of Huffman and *costs* 42–49% in front of TPAQ
   (I = 7.3–7.7). Any stage that turns repeats into tokens hides from the mixer what it already predicts almost for free.
2. **Short dedupe and any backend with a match finder.** 48-byte anchors have I = 2.6–3.3 and lose outright everywhere except zstd -3. The
   loss grows with backend strength: +7% (L9), +8% (xz), +19–21% (CM). At 512 bytes the loss nearly vanishes, so dedupe is a *speed* tool: it removes
   bytes from the mixer for about 1% in size, but 4–7% on the snapshot tar, where it matters most.
3. **Long window and dedupe** are the same part twice: d512 saves zstd -3 21% on express, and 0.6% once `--long` is on.
4. **Digit columns and numeric contexts.** Columns save 14–36% on linux.log for LZ and BWT, whose contexts cannot see the digit above, and cost aerc 23% on
   the same file, because its mixer already has that context and the rewrite breaks its line match. The information is real, its place is the
   model, not a transform. This agrees with research/space/DECISION.md.
5. **Independent pair.** Dedupe and digit columns touch different bytes: I = 0.96–1.04 in every backend.

Consequence for aerc: the current shape (match prediction inside the mixer, structure as contexts, no front transform) is the one this matrix
supports. The only stage worth keeping for speed is dedupe at 512 bytes or more, with its size cost charged on snapshots.

**Limits.** One 12.6 MB development subset, six files, one snapshot project; no intervals. `huff` as reference inflates I for every match-removing
stage, so compare I within a column, not across columns. An explanation for each cell was not tested separately.

### Total bytes

| backend | none | d512 | d48 | dig | lane | d512+dig | d48+dig |
|---|--:|--:|--:|--:|--:|--:|--:|
| huff | 7466678 | 5152169 | 2707302 | 7386342 | 6311447 | 5067084 | 2697787 |
| zstd-3 | 1405916 | 1352660 | 1345993 | 1408703 | 1738627 | 1324961 | 1357768 |
| zstd-3-long | 1337757 | 1336274 | 1345772 | 1283859 | 1683223 | 1290744 | 1348382 |
| aerc-9 | 1068488 | 1068579 | 1140073 | 1061579 | 1370108 | 1068829 | 1155309 |
| xz-lc4-d64m | 1004844 | 1003564 | 1087684 | 1030128 | 1324028 | 1032044 | 1113672 |
| bzip3-b48 | 1075898 | 1072008 | 1126729 | 1053244 | 1358548 | 1052805 | 1115016 |
| bsc-b48-e2 | 1127942 | 1100070 | 1133052 | 1086668 | 1390162 | 1058998 | 1113634 |
| aerc-10 | 822178 | 830450 | 982063 | 885139 | 1158970 | 893231 | 1016707 |
| aerc-11 | 785184 | 790925 | 947858 | 844112 | 1106422 | 850480 | 981041 |

### Change against the backend alone

| backend | none | d512 | d48 | dig | lane | d512+dig | d48+dig |
|---|--:|--:|--:|--:|--:|--:|--:|
| huff | +0.0% | -31.0% | -63.7% | -1.1% | -15.5% | -32.1% | -63.9% |
| zstd-3 | +0.0% | -3.8% | -4.3% | +0.2% | +23.7% | -5.8% | -3.4% |
| zstd-3-long | +0.0% | -0.1% | +0.6% | -4.0% | +25.8% | -3.5% | +0.8% |
| aerc-9 | +0.0% | +0.0% | +6.7% | -0.6% | +28.2% | +0.0% | +8.1% |
| xz-lc4-d64m | +0.0% | -0.1% | +8.2% | +2.5% | +31.8% | +2.7% | +10.8% |
| bzip3-b48 | +0.0% | -0.4% | +4.7% | -2.1% | +26.3% | -2.1% | +3.6% |
| bsc-b48-e2 | +0.0% | -2.5% | +0.5% | -3.7% | +23.2% | -6.1% | -1.3% |
| aerc-10 | +0.0% | +1.0% | +19.4% | +7.7% | +41.0% | +8.6% | +23.7% |
| aerc-11 | +0.0% | +0.7% | +20.7% | +7.5% | +40.9% | +8.3% | +24.9% |

### Interaction I (stage x backend, huff as neutral reference)

| backend | none | d512 | d48 | dig | lane | d512+dig | d48+dig |
|---|--:|--:|--:|--:|--:|--:|--:|
| zstd-3 | 1.00 | 1.39 | 2.64 | 1.01 | 1.46 | 1.39 | 2.67 |
| zstd-3-long | 1.00 | 1.45 | 2.77 | 0.97 | 1.49 | 1.42 | 2.79 |
| aerc-9 | 1.00 | 1.45 | 2.94 | 1.00 | 1.52 | 1.47 | 2.99 |
| xz-lc4-d64m | 1.00 | 1.45 | 2.99 | 1.04 | 1.56 | 1.51 | 3.07 |
| bzip3-b48 | 1.00 | 1.44 | 2.89 | 0.99 | 1.49 | 1.44 | 2.87 |
| bsc-b48-e2 | 1.00 | 1.41 | 2.77 | 0.97 | 1.46 | 1.38 | 2.73 |
| aerc-10 | 1.00 | 1.46 | 3.29 | 1.09 | 1.67 | 1.60 | 3.42 |
| aerc-11 | 1.00 | 1.46 | 3.33 | 1.09 | 1.67 | 1.60 | 3.46 |

### Dedupe x digit columns within one backend: I = S(both)S(none)/(S(dedupe)S(dig))

| backend | d512, dig | d48, dig |
|---|--:|--:|
| huff | 0.994 | 1.007 |
| zstd-3 | 0.978 | 1.007 |
| zstd-3-long | 1.006 | 1.044 |
| aerc-9 | 1.007 | 1.020 |
| xz-lc4-d64m | 1.003 | 0.999 |
| bzip3-b48 | 1.003 | 1.011 |
| bsc-b48-e2 | 0.999 | 1.020 |
| aerc-10 | 0.999 | 0.962 |
| aerc-11 | 1.000 | 0.963 |

### Per file, change against the backend alone

| file | backend | d512 | d48 | dig | lane |
|---|---|--:|--:|--:|--:|
| jq.patch | zstd-3 | -0.1% | -1.7% | +5.5% | +26.3% |
| jq.patch | zstd-3-long | +0.1% | -0.6% | +4.4% | +26.2% |
| jq.patch | aerc-9 | +0.0% | +3.0% | +5.4% | +29.2% |
| jq.patch | xz-lc4-d64m | -0.1% | +3.9% | +6.6% | +31.4% |
| jq.patch | bzip3-b48 | -0.1% | -0.4% | +4.5% | +24.8% |
| jq.patch | bsc-b48-e2 | -1.0% | -5.6% | +1.0% | +20.3% |
| jq.patch | aerc-10 | +0.1% | +5.6% | +6.7% | +32.8% |
| jq.patch | aerc-11 | +0.1% | +7.8% | +6.6% | +33.8% |
| express.tar | zstd-3 | -21.0% | -25.5% | +14.7% | +40.8% |
| express.tar | zstd-3-long | -0.6% | -2.7% | -1.7% | +73.2% |
| express.tar | aerc-9 | +0.4% | +6.4% | +0.1% | +70.7% |
| express.tar | xz-lc4-d64m | +0.4% | +5.9% | +1.2% | +71.0% |
| express.tar | bzip3-b48 | -3.3% | +2.1% | +0.4% | +76.2% |
| express.tar | bsc-b48-e2 | -14.1% | -10.2% | +2.1% | +65.5% |
| express.tar | aerc-10 | +6.6% | +25.6% | +5.9% | +94.2% |
| express.tar | aerc-11 | +4.3% | +25.0% | +5.8% | +90.5% |
| swesmith-a.jsonl | zstd-3 | -0.9% | -1.9% | -5.4% | +26.7% |
| swesmith-a.jsonl | zstd-3-long | -0.1% | -0.1% | -6.2% | +22.6% |
| swesmith-a.jsonl | aerc-9 | -0.0% | +2.9% | -6.9% | +15.6% |
| swesmith-a.jsonl | xz-lc4-d64m | -0.3% | +3.7% | -3.8% | +17.1% |
| swesmith-a.jsonl | bzip3-b48 | +0.2% | +4.9% | -5.0% | +20.4% |
| swesmith-a.jsonl | bsc-b48-e2 | -0.8% | +4.3% | -4.8% | +21.0% |
| swesmith-a.jsonl | aerc-10 | +1.4% | +14.6% | +0.9% | +27.5% |
| swesmith-a.jsonl | aerc-11 | +0.5% | +14.4% | -0.9% | +24.6% |
| linux.log | zstd-3 | +0.2% | +7.7% | -33.7% | -17.1% |
| linux.log | zstd-3-long | +0.1% | +7.0% | -37.9% | -20.6% |
| linux.log | aerc-9 | -0.2% | +28.4% | -25.3% | -5.4% |
| linux.log | xz-lc4-d64m | +0.0% | +40.8% | -13.8% | +6.9% |
| linux.log | bzip3-b48 | +0.1% | +16.1% | -35.6% | -19.2% |
| linux.log | bsc-b48-e2 | +0.0% | +16.4% | -36.1% | -22.2% |
| linux.log | aerc-10 | +0.4% | +107.9% | +23.1% | +49.1% |
| linux.log | aerc-11 | +0.2% | +104.9% | +23.9% | +47.3% |
| ghe-a.jsonl | zstd-3 | -0.7% | -0.5% | +10.1% | +35.0% |
| ghe-a.jsonl | zstd-3-long | -0.4% | +1.7% | +8.9% | +33.0% |
| ghe-a.jsonl | aerc-9 | -0.2% | +4.7% | +8.0% | +28.6% |
| ghe-a.jsonl | xz-lc4-d64m | -0.6% | +5.5% | +10.3% | +31.2% |
| ghe-a.jsonl | bzip3-b48 | +0.4% | +13.4% | +10.3% | +35.9% |
| ghe-a.jsonl | bsc-b48-e2 | -0.1% | +13.2% | +7.9% | +35.7% |
| ghe-a.jsonl | aerc-10 | -0.2% | +25.8% | +13.1% | +37.7% |
| ghe-a.jsonl | aerc-11 | +0.5% | +26.2% | +13.4% | +38.4% |
| ci-fd.log | zstd-3 | +0.0% | -1.3% | -27.1% | +4.9% |
| ci-fd.log | zstd-3-long | +0.0% | +0.4% | -27.0% | +5.4% |
| ci-fd.log | aerc-9 | +0.0% | +8.9% | -18.4% | +9.2% |
| ci-fd.log | xz-lc4-d64m | +0.0% | +10.6% | -11.8% | +15.1% |
| ci-fd.log | bzip3-b48 | +0.0% | +3.4% | -21.1% | +14.0% |
| ci-fd.log | bsc-b48-e2 | +0.1% | +6.2% | -20.3% | +16.8% |
| ci-fd.log | aerc-10 | +0.0% | +25.1% | -2.8% | +27.2% |
| ci-fd.log | aerc-11 | +0.0% | +25.1% | -2.8% | +27.2% |

### Stage x coder inside kanzi, total bytes (I against NONE and HUFFMAN)

| stage | HUFFMAN | CM | TPAQ |
|---|--:|--:|--:|
| NONE | 7466678 (1.00) | 5016820 (1.00) | 883578 (1.00) |
| LZX | 1374484 (1.00) | 1270270 (1.38) | 1258226 (7.74) |
| BWT | 1529068 (1.00) | 1387862 (1.35) | 1314206 (7.26) |
