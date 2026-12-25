# RC2, sixth candidate: audit

Tag `rc2-candidate6` (commit 35c5cac), clean clone in scratch/audit6/repo, macOS (Darwin 25.6.0), 10 cores, 16 GiB, 2026-12-25, 06:49 to 08:14. I did not write the codec. Plan: bench/RC2_FREEZE.md.
Raw rows and logs: scratch/audit6/raw (`R` below). My programs: scratch/audit6/own.

**The goal is not met.** Level 12 passes C1 on both sets. It misses C3 on both, in wall time and in the strict reading. C2 is not separable on general and narrowly missed on holdout4 in wall time, and missed by a factor of 3.7 to 5.0 in the strict reading.

Step 1 passed: I found no crash, hang, quadratic time, wrong content or exceeded memory limit. The crash of candidate 5 is repaired; my program crashes candidate 5 and does not crash this one.

## Verdicts, misses first

| | Verdict | Number | Command |
|---|---|---|---|
| C3 decode against gzip -6 | **missed, wall and strict** | wall: general 0.847 s against 0.473 (1.79 times), holdout4 0.794 against 0.493 (1.61 times). Strict: 3.486 CPU s against 0.453 (7.7 times), 2.720 against 0.475 (5.7 times) | S |
| C2 encode against gzip -6, general | **not separable on wall, missed on strict** | wall 8.09 s against 8.50 (-4.8%); strict 31.45 CPU s against 8.46 (3.7 times) | S |
| C2 encode against gzip -6, holdout4 | **missed on wall (narrowly) and on strict** | wall 12.14 s against 10.99 (+10.5%); strict 54.68 CPU s against 10.95 (5.0 times) | S |
| C1 smaller than LZMA2 | **met on both** | holdout4: 108,798,260 against 109,853,940 of xz -9e (-0.96%; xz-lc4-d128m 109,892,516). general: 71,709,103 against 73,780,732 (-2.81%; 74,153,316) | Z |
| C4 level 10 on developer data | met, by 0.02 points | RC1 holdout 7,702,945 against 10,084,464: 23.62% smaller, 23.6% needed. val 5,656,368, equal to RC1 to the byte | Z |
| C5 decode CPU of level 10 on general | **met** | 23.2 CPU s (limit 36.0; five runs: 22.9 22.8 23.6 23.7 23.8) and 67,150,199 bytes (limit 67,361,665), load 4 to 6 | c5.sh |
| C6 exactness | met within what was tested | step 1 below; every aerc round trip on every set was exact | step 1 |
| C7 memory | met | highest decoder peak 192 MiB (limit 256); encoder up to 2.5 GiB, see C7 below | S, Z, rss.sh |
| C8 OpenZL and libaec | met (a measuring duty). The codec loses clearly on some typed data | see "Typed data" | Z |

* S = `bash repo/bench/session.sh 5 MANIFEST DATA OUT repo/bench/codecs_rc2.txt aerc-12 gzip-6 libdeflate-6 pdeflate-6 aerc-12-T1` (time.sh). Z = `bash repo/bench/run.sh MANIFEST DATA OUT CODECS JOBS` (sizes.sh, trained.sh, typedtr.sh).
* C1 to C3 are therefore not met together. C4 does not hold for the configuration of C1 to C3 either: level 12 takes 11,490,191 bytes on the RC1 holdout, 13.9% more than xz-lc4-d64m, and 7,583,968 on val.

### How firm C2 on holdout4 is

* It lies on the 10% line. The margin is 10.5% of gzip's time and 9.5% of level 12's own. The verdict takes gzip as the base, as the earlier reports do.
* Ratios of the five rounds: 1.133, 1.073, 1.149, 1.116, 1.106.
* I repeated the pair once, alone, after all other runs (not in the plan, and it does not change the verdict): 11.70 s against 10.87, +7.6%, rounds 1.076 to 1.110. That would be "not separable".
* Read together: about 8 to 10% slower, in every one of ten rounds. Nothing here supports "faster".
* On general level 12 was faster in all five rounds, by 1 to 8%. By file it encodes faster on 8 of 24 (general) and 6 of 28 (holdout4), and decodes faster on 2 and 4.

### How firm C1 on holdout4 is

* The gain is 1,055,680 bytes and does not hang on one file: without any single file level 12 is still smaller.
* Level 12 is smaller than the better xz of the file on 13 of 28 files. Drawing 28 files at random with replacement, it wins the total in 75% of 20,000 draws (92% on general) (sens.py).
* So it is better supported than on holdout3 (55%), but still no proof for such data in general.

## Time: five alternating runs, sums over files of the medians

One process at a time, nothing of mine beside them. 1-minute load 3.5 to 8.7. When the general session started, a virtual machine that is not mine showed 222% CPU; I left it alone.

| set | codec | encode wall | encode CPU | decode wall | decode CPU | peak RSS MiB, encode / decode |
|---|---|--:|--:|--:|--:|--:|
| general | **aerc-12** | 8.09 | 48.09 | 0.847 | 4.409 | 1594 / 174 |
| | aerc-12-T1 | 31.58 | 31.45 | 3.545 | 3.486 | 686 / 174 |
| | gzip-6 | 8.50 | 8.46 | 0.473 | 0.453 | 2 / 1 |
| | libdeflate-6 | 3.01 | 2.98 | 0.455 | 0.420 | 132 / 132 |
| | pdeflate-6 (Deflate on all cores) | 0.61 | 3.59 | 0.227 | 0.506 | 137 / 132 |
| holdout4 | **aerc-12** | 12.14 | 78.21 | 0.794 | 3.603 | 1371 / 128 |
| | aerc-12-T1 | 54.81 | 54.68 | 2.761 | 2.720 | 579 / 124 |
| | gzip-6 | 10.99 | 10.95 | 0.493 | 0.475 | 2 / 1 |
| | libdeflate-6 | 3.26 | 3.23 | 0.520 | 0.493 | 48 / 47 |
| | pdeflate-6 | 0.69 | 3.91 | 0.215 | 0.611 | 51 / 47 |

* Strict against libdeflate -6: 11 and 17 times the encode CPU, 8.3 and 5.5 times the decode CPU. Against Deflate with as many threads: 13 and 18 times the encode wall time, 3.7 times the decode wall time on both sets.
* The plan expected C2 "probably not separable": right on general, just outside on holdout4. It expected C3 missed by 1.5 to 1.9: right on both. C1 between -3% and +1% on holdout4: right.

## Step 1

| Check | Result |
|---|---|
| Build, `make test`, `test-reference`, `test-math` | no warnings seen; exit 0 |
| `make sanitize` | exit 0, run as its two halves side by side (R/sanitize-test.log, R/sanitize-ref.log) |
| Control: candidate 5 with my program | crashes (exit 138) with 6 and 10 threads on 90,000 bytes of noise repeated to 3 MB; candidate 6 is exact |
| Hostile content (attack.c, gen.h) | 22 kinds: periods of even and odd lengths, with and without errors, Fibonacci, tribonacci, Thue-Morse, paper folding, growing runs, nested repeats, repeats across 1 MiB borders, palindromes, counters and others. Levels 10 and 12, 1 byte to 67 MB, selected thread counts from 1 to 16. About 5,900 encodes with decode: 0 bad, same bytes for every thread count, heap never above the announced value |
| Small stacks | library threads with 64 KiB (512 KiB is the default of macOS): 0 bad, up to 17 MB at level 12 and 3 MB at level 10 |
| Quadratic time | none. Worst at level 12 above 1 MB: 0.92 CPU s per MB; two-letter noise with a 1 MiB period costs 0.65 to 0.83 per MB from 2 to 17 MB. Level 10 up to 1.4 per MB. Content that defeats the pivots of the sorter costs up to 4 times its shuffled records at level 12 (at most 2.3 CPU s for 12 MB), 2.6 times at level 10 |
| Suffix sorter against the induced sort (sorts.c) | 2,600 contents without and 250 with sanitizers, 1 to 16 threads, up to 3 MB: every completed order equal. It gives up on 15 to 29% of these hostile contents, mostly small ones, and the linear sort takes over |
| Damaged BWT payloads (bwtdmg.c) | about 4,800 decodes with sanitizers, 1 to 16 threads, aimed at start positions, size table and segments: no stray access. No race among 288 more with the thread sanitizer |
| Ring attack | 300 cases plain, 50 with address and undefined-behaviour sanitizers, 16 with the thread sanitizer: 0 bad. One of these reached my time limit; repeated with a longer one it ended normally |
| Damage at block headers of real frames | 480 cases with sanitizers: all refused |
| Failing allocations | 1,264 points at levels 10 and 12, no leak, no wrong status; two of the five runs stopped at my cap of 400 points |
| Thread counts through `aerc` | nine runs (six files at level 12, three at level 10): same bytes with 1 to 16 and 40 threads, exact with as many decoder threads; the least `-M` for one thread suffices for up to 16 |
| Other decoders | the independent decoder reads those nine frames; candidate 5 reads them and this one reads candidate 5's |
| Pipes | mozilla, nci, samba and enwik8 (100 MB) at levels 10 and 12: exact with default limits, 1 and 10 threads |

By reading: recursion in src/bwt/sort.c is bounded by DEEP / 8 levels plus the halvings of the partition, and a damaged start row still gives the inverse a complete table.

## Defects

None that loses data, corrupts memory or breaks an enforced limit. Smaller ones:

* **The README understates the memory of the level 10 encoder, the default.** It says "up to 1.7 GiB to encode" and "1.7 GiB on ten". mozilla with ten threads takes 2,468 to 2,518 MiB in three of four runs (2,180 in the other). Not new: candidate 5 takes 2,638. The heap stays below what `aer_encoder_memory` announces.
* src/lza/parse.c, `optimal`: a path price of 2^31 or more is set to 0, which a block of 1 MiB that hardly shrinks could reach. The output stays valid (noise is in the tests); at worst it is a little larger. I did not measure how much.

## Sealed holdout4

Opened once, 2026-12-25 07:27:10 +0200, after step 1 had passed. All 28 hashes and sizes equal manifests/holdout4.csv. The directory also holds a folder `.rows` that the manifest does not list; I looked at its file names only. The mode is now 500.

| codec | bytes | against the better LZMA2 | peak RSS MiB, encode / decode | exact |
|---|--:|--:|--:|---|
| aerc-10, default threads | 101,764,390 | -7.4% | 1731 / 167 | 28 |
| aerc-10 | 101,764,390 | -7.4% | 844 / 131 | 28 |
| bzip3-b48 | 107,014,884 | -2.6% | 246 / 247 | 28 |
| kanzi-l7 | 107,464,371 | -2.2% | 167 / 167 | 28 |
| bsc-b48-e2 | 107,913,862 | -1.8% | 152 / 154 | 28 |
| **aerc-12** | **108,798,260** | -1.0% | 1245 / 127 | 28 |
| **xz-9e** | **109,853,940** | +0.0% | 282 / 25 | 28 |
| xz-lc4-d128m | 109,892,516 | +0.0% | 346 / 25 | 28 |
| brotli-11 | 110,505,572 | +0.6% | 344 / 27 | 28 |
| 7z-ppmd-o8-m192 | 112,117,687 | +2.1% | 197 / 196 | 28 |
| zstd-19 | 113,731,086 | +3.5% | 93 / 13 | 28 |
| openzl-lz-trained | 122,671,975 | +11.7% | 2102 / 125 | 28 |
| openzl-serial | 129,398,871 | +17.8% | 159 / 123 | 28 |
| gzip-6 | 135,284,020 | +23.1% | 2 / 1 | 28 |
| libaec-8 | 347,232,254 | +216.1% | 21 / 21 | 15; the other 13 come back padded, prefix exact |
| libaec-16 | 372,103,747 | +238.7% | 41 / 41 | 15; 10 padded with exact prefix; 3 of odd length differ |

OpenZL (untyped here) and libaec are not made for such files. bzip3, kanzi and bsc are all smaller than level 12 in total.

| file | bytes | aerc-10 | aerc-12 | xz-9e | xz-lc4-d128m | gzip-6 | level 12 to best xz | smallest of all rows |
|---|--:|--:|--:|--:|--:|--:|--:|---|
| adam.pdf | 584641 | 491,803 | 499,525 | 497,012 | 496,916 | 507,655 | +0.5% | brotli-11 (level 10 +0.0%) |
| adult.csv | 3974305 | 183,404 | 209,439 | 292,208 | 290,420 | 439,742 | -27.9% | aerc-10 |
| c14.fits | 25165824 | 18,792,930 | 18,969,196 | 19,770,476 | 19,842,796 | 20,640,352 | -4.1% | aerc-10 |
| curl.tar | 20797440 | 1,833,389 | 2,396,377 | 2,266,932 | 2,259,084 | 3,457,946 | +6.1% | aerc-10 |
| d3.js | 587043 | 84,419 | 120,955 | 114,088 | 113,836 | 138,927 | +6.3% | aerc-10 |
| duckdb.wasm | 25165824 | 2,307,596 | 2,786,363 | 2,571,880 | 2,559,024 | 4,350,752 | +8.9% | aerc-10 |
| elegans.fna | 25165824 | 6,330,140 | 6,931,711 | 6,767,964 | 6,763,276 | 8,083,384 | +2.5% | bzip3-b48 (level 10 +1.0%) |
| elegans.gff | 25165824 | 262,317 | 897,026 | 856,244 | 851,216 | 1,363,345 | +5.4% | aerc-10 |
| ersst.nc | 19018028 | 18,813,108 | 18,938,313 | 18,757,020 | 18,752,308 | 18,929,613 | +1.0% | brotli-11 (level 10 +1.3%) |
| faust.txt | 218440 | 62,553 | 72,400 | 76,124 | 76,116 | 85,837 | -4.9% | 7z-ppmd-o8-m192 (level 10 +0.5%) |
| hewikibooks.xml | 25165824 | 3,847,563 | 4,148,758 | 4,180,880 | 4,165,604 | 6,048,846 | -0.4% | bsc-b48-e2 (level 10 +3.6%) |
| kalevala.txt | 658382 | 139,539 | 167,856 | 172,152 | 171,948 | 214,920 | -2.4% | aerc-10 |
| kodim03.bmp | 1179702 | 365,186 | 402,093 | 453,504 | 450,352 | 570,519 | -10.7% | aerc-10 |
| kodim11.bmp | 1179702 | 507,020 | 537,734 | 576,952 | 572,200 | 699,629 | -6.0% | bzip3-b48 (level 10 +0.0%) |
| kodim22.bmp | 1179702 | 635,359 | 662,795 | 740,160 | 735,144 | 858,701 | -9.8% | kanzi-l7 (level 10 +0.8%) |
| kreise.geojson | 8106409 | 850,479 | 1,042,495 | 1,002,192 | 999,864 | 2,063,732 | +4.3% | aerc-10 |
| l3.safetensors | 25165824 | 21,041,415 | 21,100,070 | 22,106,844 | 22,085,444 | 22,737,754 | -4.5% | aerc-10 |
| matplotlib-win.tar | 20572160 | 4,871,909 | 5,208,789 | 4,926,912 | 4,933,896 | 7,771,249 | +5.7% | aerc-10 |
| noto-ethiopic.ttf | 309844 | 83,572 | 97,289 | 90,840 | 90,604 | 116,368 | +7.4% | aerc-10 |
| owid-covid.csv | 25165824 | 1,487,590 | 2,185,954 | 2,096,828 | 2,072,892 | 2,769,881 | +5.5% | aerc-10 |
| phase.wav | 7442284 | 2,778,520 | 3,068,516 | 3,125,548 | 3,197,512 | 4,306,327 | -1.8% | aerc-10 |
| postgres.tar | 25165824 | 2,998,219 | 3,634,122 | 3,442,056 | 3,429,320 | 5,095,104 | +6.0% | aerc-10 |
| scala.tar | 16384000 | 2,342,222 | 2,577,461 | 2,439,572 | 2,420,120 | 3,976,222 | +6.5% | aerc-10 |
| sklearn-arm64.tar | 25165824 | 3,323,187 | 3,529,119 | 3,406,332 | 3,456,244 | 6,878,776 | +3.6% | aerc-10 |
| slwikisource.xml | 25165824 | 6,223,456 | 6,692,005 | 7,007,976 | 6,999,772 | 9,212,848 | -4.4% | bzip3-b48 (level 10 +4.5%) |
| titanic.db | 69632 | 8,055 | 10,194 | 9,648 | 9,572 | 11,592 | +6.5% | aerc-10 |
| usask.log | 25165824 | 910,080 | 1,659,851 | 1,807,944 | 1,801,020 | 3,268,359 | -7.8% | aerc-10 |
| wasm-spec.html | 18626924 | 189,360 | 251,854 | 297,652 | 296,016 | 685,640 | -14.9% | aerc-10 |

* Level 12 loses most, in percent, on duckdb.wasm (+8.9%), noto-ethiopic.ttf (+7.4%), scala.tar and titanic.db (+6.5%), d3.js (+6.3%) and curl.tar (+6.1%). It wins most on adult.csv (-27.9%) and wasm-spec.html (-14.9%).
* Level 10 is the smallest of the measured rows on 20 of 28 files. The other eight are marked in the last column.

## C7: peak memory of encoder and decoder

| configuration | set | encoder, MiB | decoder, MiB |
|---|---|--:|--:|
| level 12, ten threads | general / holdout4 | 1594 / 1380 | 174 / 128 |
| level 12, one thread | general / holdout4 | 686 / 579 | 174 / 124 |
| level 10, one thread | general (six files) / holdout4 | 1095 / 844 | 192 / 131 |
| level 10, ten threads | general (six files) / holdout4 | **2518** / 1731 | 192 / 167 |

* The six files are enwik8, mozilla, webster, nci, samba and x-ray; the highest encoder value is mozilla, the highest decoder value enwik8.
* Heap of the encoder on mozilla with ten threads, against the value announced by `aer_encoder_memory`: level 12 2,061 of 2,432 MiB, level 10 2,177 of 2,860 MiB.
* bench/PROTOCOL.md allows encoders 1 GiB, RC2_PROTOCOL.md sets no limit for them.

## Typed data (C8)

| file | aerc-10 | aerc-12 | best rival |
|---|--:|--:|---|
| sao | 4,678,364 | 4,579,065 | OpenZL sao, trained: **2,269,954**; untrained 3,513,048 |
| radar (sar32bit.dat) | 305,908 | 328,890 | OpenZL u32, trained: **293,489** |
| x-ray | 3,657,993 | 3,863,196 | bzip3: **3,657,083** |
| mr | **2,118,179** | 2,240,214 | bzip3: 2,119,990 |

All codecs of typed.txt on all four files, the trained profiles only where they fit (R/typed-summary.txt). All untrained rows equal those of the audit of candidate 5 to the byte. libaec pads mr and sao.

## Numbers that disagree with the documents of the tag

* README, level 12: "encodes 25 to 34% slower than gzip -6", "0.3% on a sealed mixed set" and "gzip -6 is 1.6 to 1.9 times faster" describe candidate 5. Here: 5% faster to 10% slower, 1.0% on holdout4, 1.6 to 1.8 times. Decoding ran at 372 and 501 MB/s, 90 and 146 MB per CPU second.
* README, level 10: 1.7 GiB to encode is too low, see Defects.
* STATUS, "4% faster than gzip -6 on both sets": confirmed on general (-4.8%). It does not carry over to holdout4 (+10.5%, repeat +7.6%).
* Confirmed: -2.8% on general; -0.14% on holdout3 (87,927,445 bytes); 67,150,199 bytes at level 10.
* Not confirmed, because not measured: the speeds of levels 1, 9, 10 and 11, the encode and decode times on holdout3, and the intermediate numbers of the ledger (R41 to R53).

## Not checked

* One computer, Apple Silicon only; no Linux, no x86.
* Level 10 was not timed for encoding, and its decoding with several threads was not timed. My hostile contents ran under the thread sanitizer at level 12 only.
* Levels 1 to 9 and 11, and the options `-w`, `-b` and `-r`, only through the tests of the repository.
* Level 10 above 64 MiB with four kinds of hostile content on ten threads, and with enwik8 on one and ten decoder threads.

## Deviations and conditions

* C5: the frames were written once and decoded five times (c5.sh), instead of five full runs. CPU is user plus system time of the process.
* Size runs went several at a time beside OpenZL's training, with load up to 79. Their times are used nowhere.
* OpenZL's training on holdout4 was split over four processes side by side, two minutes per file. Under this load its rows may be somewhat larger than on a free machine.
* The repeat of C2 on holdout4, the holdout3 size and the memory runs of level 10 are additions to the plan.
* I read the previous auditor's report and scripts and reused some of the programs (ring.c, dmg.c, nomem.c, killer.c, agg.py, sens.py), with new seeds for the first two. The content generators, the sorter comparison and the attack on the inverse are new.
* For the RC1 holdout I used the copy of its manifest with another split name, because bench.c refuses the name "holdout".
* No commit, push, download, upload or subagent. scratch/b/dl-holdout was not touched. Written only below scratch/audit6, apart from temporary files.
