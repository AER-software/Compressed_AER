# Benchmark protocol

Declared 2026-12-22, before the first dev-smoke / train / val measurement. (One 167 KB train file, ci-fd.log, had been
run through all codecs to debug command lines; nothing in the rules was derived from it.)

## Data

- Splits `train`, `val`, `holdout` are disjoint by whole project / log generator / dataset. `dev-smoke` is a subset of train.
- `small-*`: 1 KiB–1 MiB messages cut at fixed offsets from the same split. `solid-*`: all files of a split concatenated.
- `general` (Silesia, Canterbury, enwik8): descriptive only, never used to choose anything.
- **Holdout is sealed.** Only hashes, sizes and families are public (manifests/holdout.csv). No compressor has been run on it.
  `bench` refuses rows whose split is `holdout` unless `BENCH_UNSEAL_HOLDOUT` is set, which only the final evaluator may do,
  once per frozen candidate family. If tuning resumes afterwards, a new holdout is required.

## Measurement

- `bench/bench.c` runs each codec command per file, forced to one thread, and records complete output file bytes, wall time,
  user+sys CPU (wait4), peak RSS, exit codes, load average, and a byte-by-byte comparison of the decoded file.
- A row counts only when both exits are 0 and the bytes match. Failures stay in the raw CSV and disqualify the codec on that split.
- Sizes are exact and deterministic. Timings come from a shared, busy laptop with no core pinning, up to three codecs at
  once, one trial: **exploratory**. CPU time, not wall time, is used. Process start-up is included.
- Framing is what each tool writes by default: xz has CRC64, zstd XXH64 (4 bytes), gzip/bzip2/bzip3 CRC32, 7z CRC32, zpaq SHA-1 plus
  the stored path (about 70 bytes), lz4 XXH32, bsc Adler-32; brotli and kanzi carry **no** checksum. No correction is applied.

## Eligibility for "aer archive"

Per 100 MiB on one core: encoder 120 s CPU, decoder 10 s CPU. Peak RAM 1 GiB encode, 256 MiB decode (absolute, not prorated).

1. CPU: the sum over a split must not exceed the sum over its files of `0.25 s + limit × bytes / 100 MiB`.
2. RAM: every file's measured peak RSS must be within the limit.
3. All files must round-trip.
4. Results within 10% of a CPU limit are printed as *borderline*; they need a quiet repeat before a headline depends on them.
5. RSS depends on file size. A configuration eligible on per-file splits must also be eligible on `solid-*` before it is called
   eligible for 100 MiB inputs.

The best eligible fixed baseline is the single command line with the fewest total bytes among eligible ones, **chosen on
val** and carried to holdout unchanged. The strongest codec at any budget is reported next to it. Slow codecs measured only on
dev-smoke are labelled so. No per-file selection among references is called a baseline; that is an ensemble.

## Statistics

`bench/agg.c`: total bytes ratio, per-family totals, median per-file change, worst file, and a paired bootstrap that resamples
projects (not files) with replacement and recomputes the total ratio: 10,000 resamples, seed 20261222 unless stated.
Intervals describe these projects only; with few clusters they are wide and are reported as such.

## Changes

Any later change is appended here with date and reason, before the holdout is opened.

- 2026-12-22, after the train/val runs, holdout unopened: lpaq8 memory levels 4–7 were added to the unconstrained table (codecs_lpaq.txt) and
  a 13-codec subset (codecs_general.txt) was used for `general`. No rule, limit or split changed. The baseline named on val is `xz-lc4-d64m`; it ties
  `xz-lc4-d128m` byte for byte per file and is preferred because it needs less RAM and stays within 1 GiB on solid-val.
- 2026-12-23, holdout unopened: baseline challenged on val with the auditor's list (audit/codecs_challenge.txt on i-audit, run by the auditor) and
  `bench/codecs_rival.txt` (raw: results/raw/rival). **No eligible rival beats 7,163,948; `xz-lc4-d64m` stands.** All runs were on E-cores.

  | codec | bytes on val | against the baseline |
  |---|--:|---|
  | kanzi-l8 | 6,277,831 | smaller, ineligible: decode RSS 449 MiB |
  | kanzi-lzp-tpaq, 32 MiB blocks | 6,393,370 | smaller, ineligible: decode RSS 282 MiB; decode CPU near the limit on a P-core (estimate) |
  | 7z-lzma-lc8 | 7,187,302 | larger by 0.33% |
  | zpaq-lz-cm (method argument corrected) | 8,172,038 | larger; also decode RSS 403 MiB |
  | kanzi-lzp-tpaq, 16 / 8 / 4 MiB blocks | 8,445,487 / 11,070,024 / 13,900,234 | larger: repeats between snapshots fall outside the block |
  | kanzi-lzx-tpaq / kanzi-lzx-cm | 8,992,317 / 9,045,950 | larger |
  | kanzi-rolzx-tpaq / bsc-b64-e2-m3 | 12,447,372 / 12,925,638 | larger |

  The near miss fails on RAM by 26 MiB, with decode CPU estimated at 14.8 s against 14.2 s (E-core time scaled by the kanzi-l8 control), and 16 MiB blocks are already at 256.9 MiB. It is the rival to quote if the RAM limit is ever raised.
  OpenZL is not in this list: it was not built.
- 2026-12-23, holdout unopened: two limits of the seal, found by the auditor. (1) manifests/holdout.csv names no projects, so an outsider can check only
  that no hash is shared with another split, not that no project is. (2) The holdout downloads were left in `scratch/b/dl-holdout`, outside the sealed
  directory. The lead removed all access rights (`chmod 000`) without listing or reading it. Nobody reported opening it, which cannot be proven.

## Final evaluation, fixed before the freeze and before any unsealing (2026-12-23)

1. Primary candidate: `aerc pack` at its default level 10, built from the tag `rc1` with `make release` and Apple clang. Secondary, never the headline: levels 11, 9 and 1.
   Baseline: `xz -T1 --lzma2=preset=9e,lc=4,pb=0,dict=64MiB,nice=273`, unchanged from val. Near miss quoted beside it: kanzi TEXT+UTF+LZP/TPAQ with 32 MiB blocks (over the RAM limit).
2. The auditor alone sets `BENCH_UNSEAL_HOLDOUT` and runs all of these once with `bench/run.sh`, one job at a time, all other workers stopped.
   The files of the holdout, concatenated in manifest order, are the solid set; it is made and measured in the same session.
3. Primary number: total complete bytes of level 10 against the baseline on the holdout files, with the bootstrap interval of `bench/agg.c`. Target: at least 3% smaller.
4. Eligibility: rules 1-5 above. Decode CPU is repeated 7 times per codec on the per-file set and on the solid set, codecs alternating; the median of the 7 sums counts, and
   all 7 are published with the load average. Bytes are exact and are not repeated. No other repeats.
5. Whatever comes out is reported. Any later change of codec, planner or format makes this holdout a used one; new claims then need new data.
6. TARGET MET: the primary number is at least 3% smaller, the whole interval is below 0, and the candidate is eligible on both sets. TARGET MISSED: otherwise, if every run is valid.
   INSUFFICIENT EVIDENCE: a run is invalid, for example a round-trip failure of the baseline.
7. Load rule for the timings of item 4, added 2026-12-23 before the freeze. On this shared laptop the same frame decoded in 6.5-7.0 s of CPU at load 3-5 and in 7.1-10.6 s at load
   10-20, because other programs of the owner compete for caches, memory and clock. So the timing starts when the 1-minute load has been below 6 for five
   minutes, waiting at most two hours; the owner's programs are not touched. If that never happens the timing runs anyway and is marked "loaded".
   Both sets of numbers, if both exist, are published. The size measurement does not wait.
8. Known before the freeze: solid-train is coded with the fastest setting the codec has (4 MiB tables, model 0, threshold 0), so no plan can make it faster. It took
   8.5-10.2 s of 7.85 allowed at load 12-20 on 2026-12-23.

## Addendum after the evaluation: 30 decode timing blocks

The brief asks for 30 timing blocks where feasible; the final evaluation used 7, which makes its timing exploratory by the brief's own wording. The holdout is
used, so the longer run is on val and solid-val: `bench/blocks.sh`, 30 blocks, codec order drawn per block, raw rows in bench/results/raw/blocks30.

| set | level 10, median (10th to 90th percentile) | limit | share | over the limit | xz |
|---|--:|--:|--:|--:|--:|
| val | 10.35 s (9.74-11.49) | 14.24 s | 72.7% | 2 of 30 | 0.52 s |
| solid-val | 8.33 s (7.58-9.39) | 10.49 s | 79.4% | 1 of 30 | 0.47 s |

All 1,020 decodes were identical to the input. Load was 6.2-14.1, so this set is "loaded" too. The blocks over the limit are the first two, when the lead was
compiling and testing on the same machine. This confirms audit finding 16: the limit holds at moderate load and can break under heavy load.
