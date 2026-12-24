# Accounting: source model, selector regret, oracle, scaling, decoder size

Measured on 2026-12-24 with the frozen codec (rc1) after the gate review (audit/GATES.md) found these parts missing. Development data only.
Predictions were written before the runs, but predictions.txt entered git together with the results, so git does not prove the order. Tools: C17, build line below. One M2 Pro, shared, load 8-22; bytes are exact, times are not precise.

    cc -std=c17 -O2 -Iinclude -Isrc -isystem third_party/xxhash research/accounting/TOOL.c build/libaer.a -lm

## Source model (`stats`, section 3)

Bits per byte, empirical, weighted by size. These numbers describe the files. They are not lower bounds, and order 2 leaves out the cost of its counts.

| | bytes | order 0 | order 1 | order 2 | in runs of 4+ | in repeats of 32+ |
|---|--:|--:|--:|--:|--:|--:|
| val | 107,323,298 | 5.50 | 3.73 | 2.22 | 11.8% | 78.8% |
| general | 314,749,364 | 5.14 | 3.85 | 2.77 | 6.1% | 23.3% |

Per file, with alphabet, repeat distance and similarity between files: results/stats-*.csv. By family in val, the share in long repeats is repo snapshots 86%,
logs 84%, JSONL events 79%, transcripts 76%, CI logs 72%, patches 43%, source trees 28%. At most 4.4% of a val file's 64-byte windows occur in another val file (CI logs
of Debian packages). **This explains where the codec works**: repeated bytes cost one cheap flag, so data without long repeats has nearly every byte mixed and overruns the time limit.

## General-purpose files

Silesia, Canterbury and enwik8, 24 files, table in bench/results/general.md: level 10 needs 67,361,665 bytes, 9.2% less than tuned xz, but **92.6 s of decode CPU where
36.0 s are allowed (257%). It is not an archive-class codec for such data.** The planner already runs at its fastest setting there. The best codec within the limits
is kanzi level 7 with 69,354,012 bytes; the smallest measured is kanzi level 8 with 62,404,382 (over the limits). Small messages (1 KiB to 1 MiB, 87 files in small-val): level 10 is the
smallest of all codecs measured, 2,428,015 against 2,802,228 for tuned xz (-13.4% [-26.3, -7.7]) and 2,666,635 for zpaq -m4, the best other codec within the limits.

## Regret (`regret`, section 3)

* **Planner.** For each val file every table size the planner may pick, 4 models and 11 thresholds were coded in full, then the threshold was refined up to the budget (results/regret-val.csv).
  Regret of the shipped output: **8,129 of 5,656,368 bytes (0.14%), all of it on caddy.tar** (1.2% there; predicted: under 1% in total). The planner stops at the 64 MiB tables because the
  threshold it finds is just acceptable; smaller tables would have been better. 14 files can be compared. For zlib.tar and libuv.log even the fastest setting is over the budget, so they say nothing.
  On five files the shipped output is up to 1.0% smaller than any single plan, because the codec plans again as it goes. Without a budget the best single plan is 4.3% smaller (predicted about 4%),
  at most 12.4% (libuv.log): the price of the decode limit. *An earlier version of this table said "0 bytes in every family". It modelled a planner without the budget cut for contents over 16 MiB; the second gate review found that.*
  Extra CPU of the planner: one probe pass, included in the encode figures.
* **Level.** Smallest of levels 0, 9 and 10 per file against always level 10: 0 bytes on val, 0 on general (predicted: up to 0.2%, wrong), 449 of 2,428,015 bytes (0.02%) on
  small-val, all on three tar pieces of 4 or 64 KiB. A selector is not worth its code.

## Oracle over rivals, the reference ensemble (`bench/oracle.sh`, sections 1.3 and 6)

Smallest rival per file plus one tag byte. No single tool gives these sizes.

| set | rivals | oracle | level 10 | |
|---|---|--:|--:|--:|
| holdout | the 4 of the sealed run | 8,699,272 | 7,702,945 | -11.5% |
| holdout | those within the limits | 10,040,134 | 7,702,945 | -23.3% |
| val | all measured | 5,855,937 | 5,656,368 | -3.4% |
| val | those within the limits | 6,916,767 | 5,656,368 | -18.2% |

## Suffix-array candidates (`suffix`, section 4.2)

One 256 KiB block per val file; the suffix array is checked against exhaustive search on the first 3,000 positions, every block is decoded.

| candidates for the level 9 parser | longest match found | payload bytes |
|---|--:|--:|
| binary tree (shipped) | 92.0% | 540,210 |
| suffix neighbours only | 100% | 555,233 (+2.8%) |
| both | 100% | 539,928 (-0.05%) |

Chain (depth 256): 85.7%. The recall prediction (over 99%) was wrong: the tree stops searching inside matches longer than 512 bytes. It hardly matters for size. No go.

## Scaling with processes (`scale`, sections 1.5 and 4.8)

The codec uses one thread; there is no multi-threaded mode. Copies at once, 9.8 MiB each, median of 3, wall time, 6 performance and 4 efficiency cores:

| | 1 | 2 | 4 | 6 | 8 | 10 |
|---|--:|--:|--:|--:|--:|--:|
| level 10 pack, MiB/s together | 7.1 | 13.5 | 24.6 | 28.6 | 30.6 | 34.6 |
| level 10 unpack | 8.6 | 16.9 | 33.1 | 38.6 | 46.5 | 42.1 |
| level 1 pack | 220 | 422 | 784 | 936 | 1105 | 1281 |

At 6 processes level 10 gives 4.0 times (pack) and 4.5 times (unpack) one process. The level 1 runs last under 0.1 s, so process start is a visible part of them.

## Decoder size and heap

Stripped arm64: reference decoder 51,024 bytes, whole `aerc` 334,032. Even with all of `aerc` charged to level 10 and nothing to xz, the holdout total is 8,036,977
against 10,084,464 (-20.3%). Allocator calls and peak heap for hermes.jsonl (10 MB) in results/heap.csv: level 10 makes 5 calls and 223 MiB to encode, 4 calls and
116 MiB to decode; level 1 makes 4 and 7 calls, 7 and 2 MiB.

## API payload, framing and time in memory (`bench/ops.c memory`, section 6)

One call each of `aer_encode` and `aer_decode`, CPU seconds, median of 5, without process start and file I/O (results/memory.csv). The frame is the complete file.

| file | level | frame | block payloads | encode s | decode s |
|---|--:|--:|--:|--:|--:|
| caddy.tar, 21.2 MB | 1 | 4,491,735 | 4,491,153 | 0.142 | 0.030 |
| | 9 | 918,727 | 918,032 | 10.87 | 0.009 |
| | 10 | 705,835 | 705,689 | 1.86 | 1.25 |
| hpc.log, 8.0 MB | 1 | 687,620 | 687,401 | 0.025 | 0.006 |
| | 9 | 404,665 | 404,250 | 11.14 | 0.006 |
| | 10 | 162,014 | 161,946 | 1.13 | 0.81 |
| hermes.jsonl, 10.3 MB | 1 | 1,167,812 | 1,167,520 | 0.072 | 0.014 |
| | 9 | 638,244 | 637,717 | 5.17 | 0.006 |
| | 10 | 441,178 | 441,093 | 1.34 | 1.06 |

Framing costs at most 0.1% of the file.

## Fast levels, whole processes

Totals over the set, CPU seconds with process start, median of 5 runs, every file round-tripped (results/latency.csv, codecs in bench/codecs_latency.txt).

| set | codec | bytes | encode s | decode s |
|---|---|--:|--:|--:|
| small-val, 87 files, 14.5 MB | aerc 1 | 3,254,197 | 0.29 | 0.22 |
| | lz4 -1 | 4,602,027 | 0.20 | 0.20 |
| | zstd -1 | 3,422,291 | 0.29 | 0.28 |
| val, 16 files, 107.3 MB | aerc 1 | 19,897,131 | 0.79 | 0.19 |
| | lz4 -1 | 30,774,968 | 0.19 | 0.12 |
| | zstd -1 | 21,390,183 | 0.24 | 0.14 |

On large files level 1 is 7% smaller than zstd -1 but needs 3.3 times its encode CPU, and 4.2 times that of lz4. On small messages process start dominates.

## Trained dictionary (`bench/dictionary.sh`, sections 2 and 6)

zstd 1.5.7, dictionary trained on small-train only, applied to small-val (87 files), level 22; every file decoded with and without it. Level 19 is alike (bench/results/dictionary.csv).

| dictionary | without | with | with, dictionary counted once | files up to 4 KiB, without / with |
|--:|--:|--:|--:|--:|
| 16,384 | 2,867,497 | 2,920,532 | 2,936,916 | 23,341 / 22,026 |
| 112,640 | 2,867,497 | 2,864,292 | 2,976,932 | 23,341 / 21,422 |
| 279,022 | 2,867,497 | 2,827,673 | 3,106,695 | 23,341 / 21,087 |

It pays only when both sides already have it, and then mostly on the smallest files. Level 10 without a dictionary needs 2,428,015 bytes. No go for aerc.
