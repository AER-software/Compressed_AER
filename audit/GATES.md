# Gate review of main at b60f5e1, 2026-12-24

Reviewer: I2, who wrote nothing here except this file. Brief: AER_COMPRESSION.md. STATUS.md was read as a list of claims only.
All commands ran on a clean clone of b60f5e1 or on this checkout; work directory `scratch/i2` (`X` below). Neither holdout directory was opened;
holdout figures come from the committed rows. Short checks briefly ran as a fourth process beside three jobs. Machine: the same M2 Pro, load 9-15, so no timing here is precise.

## Verdict: INCOMPLETE is required

The codec, its format, its correctness evidence and the holdout result stand. **G3 fails**: section 0.4 asks to "complete sections 2-5 and 8", and several
requirements of these sections were never done, although nothing blocked them. STATUS.md does not list them as exceptions. Section 0.6 forbids downgrading a
requirement, so named exceptions do not cover them. None needs a change of the codec, so the used holdout stays valid.

Separately: **TARGET MET** is supported by the committed rows (-23.6%), with the load caveat already stated in DECISION.md.

| Gate | Verdict | Reason in one line |
|---|---|---|
| G0 Control | pass, exception | tasks.csv lacks the revision and dependency columns and uses a state the brief does not have |
| G1 First release | pass | |
| G2 Trust | pass, exception | no native x86_64 and no coverage-guided fuzzing, both recorded |
| G3 Research | **FAIL** | findings 1-7: work that was possible, is missing and is not declared |
| G4 Optimization | pass, exception | the plateau rule holds as counted, but a known 1% lever on concatenated input was bounded and left out |
| G5 Evaluation | pass, exception | timings loaded and on one machine; OpenZL unevaluated (recorded) |
| G6 Handoff | pass, exception | no licence (owner); STATUS.md gives no exit results or revisions per gate and omits the gaps of G3 |

## Findings by severity

| # | Severity | Finding |
|--:|---|---|
| 1 | High | **aerc was never measured on general files or on small messages.** `bench/results/raw/{general,small-val,small-train}` hold 13, 56 and 56 codecs and no aerc row; no document says so. My own run shows level 10 at 257% of the decode limit on general data, while README.md and DECISION.md state the limit without restricting it to developer data (README only says that single files may need more). Sections 1.4 ("test general-purpose files separately") and 6 (1 KiB-1 MiB messages, separate profiles). Measured in this review, see below |
| 2 | High | **No multi-threaded scaling** (section 1.5) and no worker count study (4.8). The repository contains no such measurement or statement |
| 3 | Medium | **No source model measurements** (section 3): no order-0 or conditional entropy, run statistics, repetition distance or cross-file similarity of the corpus. Only the entropy of the four LZ streams exists (BACKENDS.md) and a split-overlap check (`bench/overlap.c`) |
| 4 | Medium | **No opportunity accounting for the shipped selector** (section 3). Regret in bytes and by family exists only for the lane transforms (research/space/DECISION.md). The level-10 planner and the block type choice have none |
| 5 | Medium | **No charged per-file oracle** of the rivals (section 6) and no ensemble table (1.3). From the committed holdout rows: see below |
| 6 | Medium | **No suffix-based match candidates** (section 4.2). Hash chain and binary tree are compared with an exact search (tests/lz/RESULTS.md) |
| 7 | Low | Section 6: no decoder size, no allocation counts, no decoder-inclusive score. (Stripped, arm64: reference decoder 51,024 bytes, whole CLI 334,032.) Section 8.2 S1: the centred digit residue in [-5,4] was never compared with the uncentred one |
| 8 | Medium | **Many predictions are missing**: "not recorded in advance" in 24 of 59 rows of experiments.csv and 69 of 73 of spacecraft-experiments.csv. Labelled honestly, but sections 0.5 and 7 require them, and this cannot be repaired afterwards |
| 9 | Medium | STATUS.md says "with the exceptions listed below" and "none hidden in a pass". Findings 1-8 are not listed |
| 10 | Low | research/space/DECISION.md, "43-67% of its speed": true for encoding only. Decoding the wavelet runs at 28-42% of LOCO, by the new resource table |
| 11 | Low | Same file, "First block": the ranges are means per family, not ranges, and are not labelled. Per scene: LOCO 0.02-0.67 ms (table 0.03-0.5), Rice 0.15-20.6 (1-19), wavelet 0.5-142 (4-140), inter-band 0.3-3.4 (1.7) |
| 12 | Low | bench/PROTOCOL.md, addendum: "All 960 decodes" is the val set alone. With solid-val there are 1,020, all identical |
| 13 | Low | Same access comparison: on msw0000395c the xz blocks cross band borders (295 blocks against 304 strips), so xz gets slightly larger blocks. "At most 3,520" checksum bytes: the largest cube has 825 strips, so 3,300 |
| 14 | Low | Stale references: research/entropy/NOTES.md and EXPERIMENTS.md name deleted or never committed Python tools (`ablate.py`, `pr.py`, `lp.py`); research/perf/NOTES.md takes tables from `budget.sh` and `plan.sh`, which are not in the repository, so those tables cannot be reproduced |
| 15 | Low | tasks.csv: no revision or dependency column; state "done" is not one of the six states of section 0.4 |
| 16 | Info | The spectral wavelet result is right, but its baseline is the 9/7 path. The 5/3 wavelet without any spectral step is already smaller (3,075,662 against 3,122,412), which strengthens "discard" |

### Measured for findings 1 and 5

`bench/run.sh`, `aerc pack -L 10`, every file decoded and compared. Rivals: the committed rows. Development data, one run at load 9-16, three jobs at once.

| set | aerc level 10 | tuned xz | change | best eligible rival | decode CPU of level 10 |
|---|--:|--:|--:|--:|--:|
| small-val, 87 messages | 2,428,015 | 2,802,228 | -13.4% [-26.3, -7.7] | zpaq-m4 2,666,635 | within the limit |
| small-train, 95 messages (tuning data) | 2,186,072 | 2,694,848 | -18.9% | zpaq-m4 2,474,085 | within the limit |
| general, 24 files, 314,749,364 bytes | 67,361,665 | 74,153,316 (128 MiB) | -9.2% | kanzi-l7 69,354,012 | **92.6 s = 257% of the limit** |

On small messages level 10 is the smallest of all measured codecs. **On general data it misses the archive class**: enwik8 took 327%, mozilla 318%, dickens 306% of its limit,
11 of the 13 files above 2 MB were over, and 100 MB of text needed 32 s. Dickens decoded alone, three times, took 3.33-3.41 s of 1.22 allowed (276%), so load is not the cause:
its first block already uses model 0 with threshold 0, the fastest pair the planner has (DECISIONS.md entry 11). kanzi-l7 is then the best eligible codec there, and kanzi-l8 (62,404,382, over the limits) the smallest measured.

Oracle for finding 5: the smallest of xz, brotli 11 and zstd -19 per holdout file plus one tag byte is 10,040,134 bytes; with kanzi (over the RAM limit) 8,699,272.
Level 10 with 7,702,945 bytes is 23.3% and 11.5% smaller. Only the codecs of the sealed run are in this oracle.

## Commands and exit codes

| Command | Exit | Result |
|---|--:|---|
| `git diff --quiet rc1 HEAD -- P` for src, include, reference, tests, Makefile | 0 x5 | **all five equal tag rc1** (eff841f) |
| `git clone . X/clone && make release` | 0 | links libSystem only |
| `make test` | 0 | |
| `make test-reference` | 0 | 1870 checks, 0 failures |
| `make test-math` | 0 | |
| `make sanitize` | 0 | ASan and UBSan, test and test-reference, 1870 checks, no report |
| `make bench-smoke` | 0 | |
| `make CC='cc -arch x86_64' release test test-reference` | 0 | Rosetta, 1870 checks, 0 failures |
| `leaks --atExit -- aerc pack / unpack / test`, levels 1, 9, 10 and a cut archive | - | 0 leaks in 7 runs |
| tag `g1`: `make release && make test` | 0 | |
| pack, test, list, unpack, cmp of section 0.4, then `aerc bench` | 0 | |
| `make -C research/space B=X/space check` | 0 | includes the sanitizer builds, `stress`, `interrupted.sh`, gate.csv and ledger byte for byte |
| `agg -b xz-lc4-d64m -c aerc-10 raw/holdout/files/*.csv` | 0 | 7,702,945 / 10,084,464, -23.616% [-34.399, -16.766] |
| `sh audit/timing.sh raw/holdout/time/*.csv` | 0 | medians 14.48 s (80.1%) and 12.19 s (86.6%) |

## Gates

**G0, pass with exception.** Capabilities: bench/PLATFORM.md. Assignments: tasks.csv, DECISIONS.md. Corpus: manifests/, bench/corpus_*.sh. Rules: bench/PROTOCOL.md.
Preliminary references: bench/results/dev-smoke.md. FORMAT.md (17:10) precedes the first encoder (src/aer.c 18:32, src/lz/encode.c 18:39). S0: bench/results/lab.md. Exception: finding 15.

**G1, pass.** Tag g1 rebuilt and tested, exit 0. tests/cli.sh covers empty, binary, repetitive, random, source and log input, truncation, output limit and no overwrite;
the invalid offset is tested by the `bad-distance-*` vectors.

**G2, pass with exception.** Independent decoder reference/aer_ref.c, 1870 checks on arm64 and x86_64, proofs/01, 02 and 05, random chunk schedules and zero-length calls in tests/frame.c,
allocator failure in tests/frame.c, differential and mutation runs in audit/FINAL.md (not repeated). Exceptions recorded there: Rosetta only, fuzzing random and not coverage-guided.
Leak checks: the harnesses count live blocks (audit/diff.c, audit/api.c), and macOS `leaks` found none in this review.

**G3, FAIL.** Present and sound: references.csv (28 entries with reasons for exclusion), SURVEY.md and INTERACTIONS.md with predictions committed first and failed ones kept,
two backends (BACKENDS.md), an original candidate with ablation and hostile case (research/structure/RESULTS.md), the snapshot experiment of 0.5, FORMAT.md, include/aer.h, all of S0-S6.
Missing: findings 1-7. Section by section:

| Section | State |
|---|---|
| 1 Contract | round trip, independence and budgets met; general files (finding 1) and thread scaling (2) missing. Shell and awk carry part of the test and table logic, listed in STATUS.md |
| 2 Survey | met; OpenZL, lzbench and RAR excluded with reasons |
| 3 Mathematics | proofs met; source model (3) and opportunity accounting (4) missing |
| 4 Branches | 1, 3-7 met; 2 lacks suffix-based candidates (6); 8 lacks worker count (2) |
| 5 Format, API | met |
| 6 Evidence | sealed run, bootstrap, baselines met; findings 1, 5 and 7 missing |
| 7 Iteration | ledger met except for predictions (8) |
| 8 Spacecraft | met, including 8.3 and drift, with finding 7 (S1). CCSDS 123 vectors and the public spectral test set are outstanding (login), as recorded |

**G4, pass with exception.** Families: entropy backend, context model and selectors, LZ parser, match model, planner, speed. Five waves with rows in research/entropy/waves.csv, a 120-minute cap
on W5, and four distinct tries below 0.1% on train and val before the freeze. Exception: research/entropy/NOTES.md estimates "about 1%" for LZ blocks on train.solid, ten times the
threshold. It is bounded, not tested, and DECISION.md calls it the most promising next experiment. The rule is met only because it counts per-file train and val.

**G5, pass with exception.** Clean clone, independent session, one sealed run, primary fixed in advance, all rows committed; every headline number recomputes. Exceptions: timings are marked "loaded",
and the single size run was over the decode limit (115% and 104%), as reported in audit/FINAL.md.

**G6, pass with exception.** README.md, examples/api.c (run by `make test`), FORMAT.md, bench/plots, LICENCES.md and DECISION.md exist; the release checks above passed on b60f5e1. Champions per class
and weaknesses are in DECISION.md. Exceptions: the repository has no licence (owner); finding 9.

## Review of commit b60f5e1

No fault found that changes a result. Everything recomputed:

| Item | Result |
|---|---|
| Resources table | all means, bytes and the 17 MiB recompute from resources.csv. Four scenes, one per family, run again: 21 of 21 rows with equal bytes, segments and seek bytes; cycles 2-17% higher at higher load. Findings 10, 11, 13 |
| Drift table | recomputes; all 32 rows of drift.csv regenerated byte for byte with `drift.sh`. The verdict on the four predictions is right |
| Spectral wavelet | recomputes; all 10 rows regenerated with equal bytes; worse on 3 of 5 as stated; 2,421,848 confirmed |
| ABLATION.md | `ablate` run on the eight files of scratch/f/mix, exit 0: all 47 rows have the stated bytes and percentages. Cycles are noise, as the file says |
| 30-block addendum | medians 10.354 and 8.330 s, percentiles, limits 14.24 and 10.49 s, 2 and 1 blocks over, xz 0.52 and 0.47 s: all correct. Finding 12 |
| `space rebuild` | accepts all 16 MER and CRISM files, exit 0; refuses one changed sample, exit 1 |
| report.c | gate and ledger equal in `make check`; `manifest` equals data/manifest.csv; `select` gives the stated 0.6-4.2% |
| plots.c | the three SVG files regenerate byte for byte |
| pcs.c | both modes run on old traces in scratch. Not compared with the deleted Python version, and it has no test |
| stress.c | missing channels, ragged rows and shuffled rows round-trip under ASan and UBSan, and a cut stream is refused |

## What would make it COMPLETE

1. Commit aerc rows for general, small-val and small-train, and quote the general result in DECISION.md; restrict the decode claim of README.md and the archive champion of DECISION.md to developer data.
2. Measure throughput with 1, 2, 4 and 6 processes, or state in one line that the codec is single-threaded and give process scaling.
3. A small C17 tool for corpus statistics (finding 3), one for planner regret by family (4), and one table for the oracle (5).
4. One suffix-array candidate run against the binary tree on short blocks (6), decoder size and allocation counts, and the centred digit test (7).
5. List finding 8 as a permanent exception and correct findings 10-15.

## Not checked in this review

The proofs line by line, the survey against upstream changelogs, native x86_64, Linux, and the audit's differential and 4 GiB runs, which were not repeated.
Cycle and time figures were checked as arithmetic from raw rows; the reruns only show that they are plausible.
