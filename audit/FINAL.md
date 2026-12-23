# Final audit of rc1

Candidate: tag `rc1`, commit eff841f4e86ce47047c4e4bc9ed3f4c9e886d9a6, contract C-0.9, 2026-12-23 20:45 to 2026-12-24 01:00.
Auditor: worker I, who wrote nothing outside `audit/` and `bench/results/raw/holdout/`. Machine: Apple M2 Pro, macOS 26.6.2, shared with its owner's programs.

## Verdict: TARGET MET

By the wording of protocol item 6, all three conditions hold:

| condition | result |
|---|---|
| at least 3% smaller than the baseline | **-23.6%**: 7,702,945 against 10,084,464 bytes (144,958,380 bytes of content) |
| the whole interval below 0 | **[-34.4%, -16.8%]**, 17 files = 17 projects, 10,000 resamples, seed 20261222 |
| eligible on both sets | decode CPU, median of 7: **80.1%** of the limit per file, **86.6%** solid. Encode CPU, RAM and round trips within the limits |

**The size result is robust. The CPU result is not robust against load.** The timings are marked "loaded": the machine never stayed below load 6 for
five minutes within the two hours allowed, so no quiet set exists. All 14 sums that count are below the limit; the highest is 96.9%. But the single
size run two hours earlier, at load 10-11, took **20.71 s of 18.07 (115%)** per file and **14.59 s of 14.07 (104%)** solid. The protocol, fixed before the
unsealing, lets the seven timings decide, and I keep to it. A claim made from this result should say: "within 10 s per 100 MiB on an M2 Pro at moderate load".

## Primary numbers

| set | aerc -L 10 | xz-lc4-d64m | change |
|---|--:|--:|--:|
| 17 files | 7,702,945 | 10,084,464 | -23.6% |
| concatenated | 8,070,821 | 9,957,020 | -18.9% |

Median file -21.2%; worst file h03.tar -6.4%; best h15.log -69.6%. No file is larger than with the baseline.

| family | files | aerc -L 10 | baseline | change |
|---|--:|--:|--:|--:|
| repo-snapshots | 5 | 4,421,743 | 5,141,528 | -14.0% |
| source-tree | 2 | 1,241,964 | 1,549,492 | -19.8% |
| patches | 2 | 485,540 | 677,480 | -28.3% |
| ci-log | 2 | 66,591 | 151,532 | -56.1% |
| jsonl-events | 1 | 72,170 | 91,544 | -21.2% |
| agent-transcripts | 1 | 765,259 | 911,192 | -16.0% |
| logs | 4 | 649,678 | 1,561,696 | -58.4% |

Four log files supply 38% of the bytes saved. Without that family the change is still -17.2% (my own check, not part of the protocol).

Other codecs, never the headline:

| codec | 17 files | against baseline | solid | eligible |
|---|--:|--:|--:|---|
| aerc -L 11 | 7,129,132 | -29.3% | 7,193,228 | no: decode CPU 149% and 200% |
| kanzi TEXT+UTF+LZP/TPAQ, 32 MiB | 8,748,571 | -13.2% | 9,067,112 | no: decode RSS 275 and 320 MiB; CPU 98% and 132% |
| brotli -q 11 | 10,201,434 | +1.2% | 10,191,666 | yes |
| aerc -L 9 | 10,592,956 | +5.0% | 10,494,662 | yes, encode CPU borderline (93% and 96%) |
| zstd -19 | 10,874,550 | +7.8% | 10,836,340 | yes |
| aerc -L 1 | 29,510,161 | +192.6% | 29,504,314 | yes |

Level 10 is also smaller than the near miss that breaks the RAM limit. Level 9, the strongest level without context mixing, loses to the baseline.

## Eligibility of level 10

Decode CPU in seconds, seven rounds, sets and codecs alternating, 00:24 to 00:39:

| set | rounds 1-7 | median | limit | share | load |
|---|---|--:|--:|--:|---|
| files | 13.43 13.39 13.52 15.85 14.48 15.21 14.66 | 14.48 | 18.07 | 80.1% | 5.9-10.3 |
| solid | 10.75 10.37 10.29 13.01 12.19 13.63 12.81 | 12.19 | 14.07 | 86.6% | 5.6-9.2 |

Baseline: medians 0.69 s (0.68-0.72) and 0.66 s (0.64-0.71). It decodes about 20 times faster than level 10.

| level 10 | files | solid | limit |
|---|--:|--:|--:|
| encode CPU | 50.7 s = 30% | 51.9 s = 31% | 100% |
| encode RSS, largest | 335 MiB | 288 MiB | 1024 MiB |
| decode RSS, largest | 124 MiB | 163 MiB | 256 MiB |
| encode speed, per CPU second / wall second | 2.7 / 2.3 MiB/s | 2.7 / 2.4 MiB/s | |
| decode speed, per CPU second (median) / wall second | 9.5 / 8.9 MiB/s | 11.3 / 10.7 MiB/s | |

`pack -o` decodes its result once before publishing it, which is included in the encode figures. The baseline encodes at 1.7 MiB/s per CPU second.

**Per-file overruns** (finding 6). The limit applies to the sum, not to single files. Median of seven against each file's own limit: h06.tar 107%, h07.tar 103%,
h14.jsonl 101%; h03.tar is at 97%. In the size run at load 10-11, 13 of 17 files were over, the worst being h03.tar at 147%.

## What was run

Everything ran on a clean clone of rc1; the tracked files were unchanged at the end. Binary: sha256 cdd21c75...8da7f3f, `make release`, Apple clang 21.0.0.

| check | result |
|---|---|
| `make test test-math` with clang; gcc-14 (`B=build-gcc CC=gcc-14`); x86_64 under Rosetta (`B=build-x86 CC='cc -arch x86_64'`) | exit 0, 0, 0 |
| `make test-reference`, same three builds | exit 0, 0, 0; 1870 checks, 0 failures each |
| `make sanitize` (ASan and UBSan, test and test-reference) | exit 0 |
| `make bench-smoke` | exit 0 |
| archive exchange clang/x86_64 and clang/gcc-14, levels 0 1 4 6 9 10 11 | 21 of 21, 14 of 14 |
| `diff 6000 11000000 1 5`, `diff 1200 11100000 6 9`, `diff 250 11200000 10 11` | exit 0; src and reference agree, memory within the declared size |
| `diff 40 11500000 10 11 16`, sanitized | exit 0 |
| `mix 800 11300000 6`; sanitized `mix 60 11400000 8 1` and `mix 1500 11600000 12 0 NOCM` | exit 0; 2,360 frames and 23,280 mutants, no disagreement |
| `api`, sanitized | exit 0, 0 deviations |
| `cli_attack.sh` | nothing new |
| `wrap 4160`, levels 10 and 1, `unpack -m 5000000000` | 4,362,076,160 bytes identical at both levels |
| FORMAT.md section 6 read against src/entropy/cm.c and reference/aer_ref.c | no discrepancy found |
| val, solid-val, solid-train for level 10 and the baseline | sizes identical to raw/c09 (val 5,656,368 and 7,163,948) |
| hashes and sizes of the holdout before the first measurement | 17 of 17 match manifests/holdout.csv |
| sealed run, 8 codecs x (17 files + solid) | exit 0, all 144 round trips valid |
| seven decode timings, 8 codecs, both sets | exit 0, all 1,008 decodes identical to the input |

Two jobs ended with a non-zero code and are not failures of the candidate. A val job (exit 143) was stopped by me because it ran eight codecs where two were
needed. The first `wrap` job (exit 1) hit the default output limit of `unpack` (finding 17); it was repeated with `-m`.

Commands to repeat it: audit/README.md.

## Findings

No critical or high finding is open.

| # | Severity | Finding | State |
|--:|---|---|---|
| 16 | Medium (headline) | Level 10 has little CPU margin on concatenated input, and load uses it up: solid holdout 73-97% in the timings but 104% in the size run. solid-train took 92%, 96% and 94% in three runs at load 9-12 here, 108% and more in the lead's runs at load 12-20 | open, accepted by protocol item 8 |
| 6 | Low | Single files exceed their own share of the CPU limit, see above. README should say that the limit holds for the sum | open |
| 17 | Low (new) | `pack` accepts and verifies content above 4 GiB, but `unpack` and `test` then refuse the archive with OUTPUT_LIMIT unless `-m` is given. aer.h documents the default; README and the message do not mention `-m` | open |
| 12 | Info | Proofs updated since phase 1. Their programs pass (`test-math`); I did not review the texts again | open |
| 15 | Low | Planner charged incompressible bytes. 8 MiB of text costs 293,067 bytes alone and 281,716 behind 4 MiB of random data | fixed |
| 1-5, 7-11, 13, 14 | | see PHASE1.md | fixed or documented |

## Judgement of the protocol

Fair: candidate, baseline, rivals, repeats, load rule and verdict wording were fixed beforehand. I sent four gaps to the lead before the unsealing, with the reading
I would use, and received no objection: clusters are the sealed projects; the loaded timings decide if no quiet set exists; encode CPU and RSS come from the single run;
item 6 is applied literally. The clusters made no difference: 17 files are 17 projects, and none of them occurs in train or val.

Deviations from my instructions: up to three background jobs ran at a time during the correctness checks, not one. The size run and the timings ran without other jobs of mine.

## What remains unverified

- Decode CPU on a quiet machine, on other CPUs, and on native x86_64 or Linux. Rosetta shows equal bytes, not speed.
- The interval describes these 17 projects only. Five of the seven families have one or two files, and the four log files come from one collection.
- h11.log shares 11.8% of its windows with earlier data according to the sealed overlap table; the other files share less than 4%.
- That nobody opened the holdout earlier. The hashes prove the content, not the secrecy (see PROTOCOL.md, "two limits of the seal").
- Fuzzing was random and differential, not guided by coverage. The reference decoder was not run above 4 GiB.
- OpenZL was not built and is not among the rivals.

This holdout is used. Any change of codec, planner or format needs new data for a new claim.
