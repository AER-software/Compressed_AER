# RC2, third candidate: audit

Tag `rc2-candidate3` (f9ae33a), clean clone, Apple clang 21, 10 cores (6+4), 16 GiB, 2026-12-24. I did not write the codec. Plan: bench/RC2_FREEZE.md. Raw rows: bench/results/raw/holdout2 (`R` below).
Earlier candidates: RC2-candidate1.md, RC2-candidate2.md.

**The goal is not met. Level 12, the configuration named for C1 to C3, misses all three on the sealed set.** Levels other than 10 and 12 were not measured. The codec itself is sound: no lost data, no refused valid file and no broken rule was found in this candidate.

## Verdicts, misses first

| | Verdict | Number | Command |
|---|---|---|---|
| C3 decode against gzip -6 | **missed, wall and strict** | wall: general 2.635 s against 0.691 (3.8 times), holdout2 1.996 against 0.618 (3.2 times). Strict: 4.573 CPU s against 0.533 (8.6 times), 3.597 against 0.509 (7.1 times) | S |
| C2 encode against gzip -6 | **missed, wall and strict** | wall: general 18.47 s against 12.17 (+52%), holdout2 21.25 against 13.04 (+63%). Strict: 21.44 CPU s against 9.70 (2.2 times), 22.93 against 10.99 (2.1 times) | S |
| C1 smaller than LZMA2 | **missed**: holds on general, fails on holdout2 | holdout2: 71,900,603 against 71,006,228 (+1.26%). general: 73,168,924 against 73,780,732 of xz -9e (-0.83%; xz-lc4-d128m 74,153,316) | Z |
| C5 decode CPU of level 10 on general | **not met in this audit**; the size half is met | 67,195,170 bytes (limit 67,361,665). CPU limit 36.0 s: one reading of 34.1 s, eighteen of 42.1 to 58.2 s, on a busy machine | T |
| C4 level 10 on developer data | met, by 0.02 points | RC1 holdout 7,702,945 against 10,084,464: 23.62% smaller, 23.6% needed. val 5,656,368, equal to RC1 to the byte | Z |
| C6 exactness | met within what was tested | see step 1; every aerc round trip in this audit was exact | see step 1 |
| C7 memory | met | highest decode RSS 174 MiB (limit 256); all rows below | Z, S |
| C8 OpenZL and libaec | met (a measuring duty). The codec loses clearly on some typed data | see "Typed data" | Z |

* S = `bench/session.sh 5 MANIFEST DATA OUT bench/codecs_rc2.txt aerc-12 gzip-6 libdeflate-6 pdeflate-6 aerc-12-T1`; Z = `bench/run.sh MANIFEST DATA OUT CODECS JOBS`; T = Z with aerc-10, repeated as described below.
* **C4 does not hold for the configuration that C1 to C3 are judged on.** Level 12 takes 11,841,254 bytes on the RC1 holdout, 17.4% more than xz-lc4-d64m, and 7,963,998 on val.
* Level 10 is far smaller than LZMA2 on holdout2 (-14.5%), but it is not the configuration judged for C1, and its decoder needs 72 CPU s there.

## Time: five alternating runs, sums over files of the medians, 1-minute load 11 to 18

| set | codec | encode wall | encode CPU | decode wall | decode CPU | peak RSS MiB, encode / decode |
|---|---|--:|--:|--:|--:|--:|
| general | aerc-12 | 18.47 | 33.74 | 2.635 | 6.224 | 1214 / 174 |
| | aerc-12-T1 | 29.44 | 21.44 | 6.031 | 4.573 | 453 / 174 |
| | gzip-6 | 12.17 | 9.70 | 0.691 | 0.533 | 2 / 1 |
| | libdeflate-6 | 4.49 | 3.53 | 0.624 | 0.494 | 132 / 132 |
| | pdeflate-6 (Deflate on all cores) | 1.66 | 4.64 | 0.364 | 0.609 | 137 / 132 |
| holdout2 | aerc-12 | 21.25 | 38.89 | 1.996 | 5.106 | 797 / 154 |
| | aerc-12-T1 | 27.88 | 22.93 | 4.294 | 3.597 | 378 / 138 |
| | gzip-6 | 13.04 | 10.99 | 0.618 | 0.509 | 2 / 1 |
| | libdeflate-6 | 3.94 | 3.35 | 0.604 | 0.480 | 35 / 35 |
| | pdeflate-6 | 1.42 | 4.44 | 0.354 | 0.586 | 38 / 35 |

* Strict against libdeflate -6: 6.1 and 6.8 times the encode CPU, 9.3 and 7.5 times the decode CPU. Against Deflate with as many threads: 11 and 15 times the encode wall time, 7.2 and 5.6 times the decode wall time.
* The machine was never quiet: programs of its owner took about six cores. That hurts a codec on ten threads more than gzip on one. Level 12 was slower than gzip in each of the five rounds on both sets, so the direction of C2 is clear **for this machine under this load**; the size of the gap is not. The developer's own session (R15) had encoding level with gzip. A quiet machine might bring C2 to "not separable"; I could not test that. C3 and the strict readings are too far off for the load to matter.

## C5: why one good reading is not a pass

| how | readings of decode CPU, s | load |
|---|---|---|
| bench.c, full run | 34.1 | 9-12 |
| own script, seven runs | 53.7 42.1 50.5 50.9 52.6 54.5 58.2 | 12-20 |
| own script, first round with a control | 56.9 | 20 |
| bench.c and own script alternating, five rounds | 44.8/43.6 52.0/50.3 50.8/50.2 44.6/46.5 45.0/56.4 | 12-18 |

* The two methods agree, so the difference comes from the machine and not from my script. CPU time rises here when other programs crowd the fast cores and the memory.
* The developer has 31.0 s. That and my 34.1 s suggest that C5 holds on a calmer machine. I did not see it hold reliably, and the criterion makes no exception for load, so I do not call it met. A quiet repeat would settle it.
* I first waited an hour for a load below 6, the rule of the RC1 audit. It is not a rule of RC2, and the load stayed near 16.

## Step 1: the candidate

* The diff to candidate 2 is one place in src/aer.c (the input buffer gets exactly the size needed) and tests/limits.c. No objection.
* Build without warnings; `make test`, `make test-reference`, `make test-math`: exit 0. The lead's sanitizer runs both end with "9772 checks passed, exit 0" (address and thread); I read those logs, I did not repeat the runs.
* D1 and D2 are fixed: v6, v7 and two real files decode with 1, 2, 3, 5, 6, 7, 8, 10, 12 and 16 threads. v6 needs 111.0 MiB with 1, 4, 7, 10 and 16 threads, fed in blocks or in 64 KiB pieces.
* Simulated decoder accounting: 330,803 random frames, 0 violations. Own mutation fuzzer with ASan and UBSan: 17,387 cases, 0 bad. Edge sizes: 59 of 59.
* tests/limits.c is sound: it fails on candidate 2 and passes on candidate 3. Weak points: it tries in effect one CM configuration, only frames of unknown size and LZA blocks of 1 MiB, and it reads a configuration byte its stub never wrote (harmless in practice).

## Sealed holdout2

Opened once, 2026-12-24 17:18:41 +0200, after step 1 had passed. All 29 hashes equal manifests/holdout2.csv. The files are still read-only.

| codec | bytes | against the better LZMA2 | peak RSS MiB, encode / decode | exact |
|---|--:|--:|--:|---|
| aerc-10 | 60,744,417 | -14.5% | 688 / 134 (default threads: 1173 / 153) | 29 of 29, also with default threads |
| bzip3-b48 | 69,378,123 | -2.3% | 247 / 247 | 29 |
| kanzi-l7 | 69,648,000 | -1.9% | 163 / 165 | 29 |
| bsc-b48-e2 | 70,328,586 | -1.0% | 146 / 146 | 29 |
| **xz-lc4-d128m** | **71,006,228** | 0 | 346 / 26 | 29 |
| xz-9e | 71,100,160 | +0.1% | 282 / 26 | 29 |
| **aerc-12** | **71,900,603** | **+1.3%** | 799 / 152 | 29 |
| brotli-11 | 72,340,840 | +1.9% | 382 / 28 | 29 |
| 7z-ppmd-o8-m192 | 74,354,033 | +4.7% | 195 / 194 | 29 |
| zstd-19 | 76,445,474 | +7.7% | 94 / 14 | 29 |
| openzl-lz-trained | 86,722,231 | +22% | 1606 / 109 | 29 |
| openzl-serial | 93,642,176 | +32% | 140 / 111 | 29 |
| gzip-6 | 99,191,305 | +40% | 2 / 1 | 29 |
| libaec-8 | 290,233,064 | | 21 / 21 | 12; the other 17 come back padded, prefix exact |
| libaec-16 | 304,387,603 | | 41 / 41 | 12; 13 padded with exact prefix; 4 of odd length come back with a wrong last byte |

OpenZL (untyped here) and libaec are not made for such files.

| file | bytes | aerc-10 | aerc-12 | xz-9e | xz-lc4-d128m | gzip-6 | level 12 to best xz | smallest of all rows |
|---|--:|--:|--:|--:|--:|--:|--:|---|
| attention.pdf | 2215244 | 1,005,084 | 1,050,732 | 1,033,444 | 1,031,580 | 1,139,408 | +1.9% | aerc-10 |
| bert-tiny.bin | 17756393 | 15,509,862 | 15,461,772 | 16,308,280 | 16,285,860 | 16,438,282 | -5.1% | kanzi-l7 (level 10 +0.9%) |
| chinook.sqlite | 1007616 | 171,825 | 239,199 | 221,324 | 228,252 | 401,935 | +8.1% | aerc-10 |
| climate.nc | 7751328 | 2,781,893 | 2,948,584 | 3,699,988 | 3,729,688 | 4,965,996 | -20.3% | bzip3-b48 (level 10 +0.1%) |
| countries.geojson | 13287234 | 2,293,635 | 3,545,256 | 2,995,252 | 2,982,212 | 4,725,936 | +18.9% | aerc-10 |
| covtype.csv | 25165824 | 1,686,805 | 2,360,679 | 2,420,012 | 2,413,224 | 3,780,536 | -2.2% | aerc-10 |
| elwikibooks.xml | 25165824 | 3,230,927 | 3,519,150 | 3,743,152 | 3,730,260 | 6,228,520 | -5.7% | bzip3-b48 (level 10 +6.8%) |
| guava.tar | 8273920 | 1,018,038 | 1,328,008 | 1,161,500 | 1,157,000 | 1,802,334 | +14.8% | aerc-10 |
| hongloumeng.txt | 2663455 | 750,873 | 793,233 | 893,108 | 892,244 | 1,158,161 | -11.1% | 7z-ppmd-o8-m192 (level 10 +2.4%) |
| horsehead.fits | 1650240 | 706,816 | 714,297 | 771,952 | 781,476 | 1,041,382 | -7.5% | aerc-10 |
| html-spec.html | 16101186 | 1,022,005 | 1,326,815 | 1,391,584 | 1,385,492 | 2,237,953 | -4.2% | aerc-10 |
| kodim05.bmp | 1179702 | 688,916 | 772,226 | 767,960 | 762,996 | 916,201 | +1.2% | kanzi-l7 (level 10 +1.2%) |
| kodim13.bmp | 1179702 | 684,787 | 737,686 | 795,220 | 789,712 | 954,953 | -6.6% | kanzi-l7 (level 10 +0.4%) |
| kodim23.bmp | 1179702 | 534,074 | 561,179 | 629,300 | 624,328 | 776,280 | -10.1% | aerc-10 |
| nasa-http.log | 25165824 | 725,010 | 1,299,351 | 1,533,280 | 1,528,688 | 2,554,413 | -15.0% | aerc-10 |
| northwind.db | 24702976 | 3,625,328 | 6,863,831 | 5,544,076 | 5,489,280 | 11,120,282 | +25.0% | aerc-10 |
| noto-arabic.ttf | 234892 | 71,685 | 87,248 | 78,328 | 78,748 | 98,229 | +11.4% | aerc-10 |
| numpy-arm64.tar | 25165824 | 3,975,204 | 4,529,142 | 4,022,692 | 4,079,016 | 6,098,162 | +12.6% | aerc-10 |
| openblas.tar | 25165824 | 770,108 | 1,365,961 | 1,072,860 | 1,060,664 | 2,641,988 | +28.8% | aerc-10 |
| owid-energy.csv | 9229369 | 1,663,798 | 2,029,657 | 2,087,660 | 2,081,952 | 2,560,658 | -2.5% | aerc-10 |
| piano.wav | 1210892 | 776,986 | 861,008 | 843,664 | 839,536 | 965,374 | +2.6% | aerc-10 |
| pywin32.tar | 20869120 | 7,335,654 | 7,705,701 | 7,206,772 | 7,204,028 | 9,279,244 | +7.0% | xz-lc4-d128m (level 10 +1.8%) |
| quijote.txt | 2225777 | 522,908 | 566,973 | 634,584 | 632,368 | 819,310 | -10.3% | bzip3-b48 (level 10 +2.6%) |
| redis.tar | 18749440 | 2,249,134 | 2,935,402 | 2,761,564 | 2,752,300 | 3,865,136 | +6.7% | aerc-10 |
| sql.wasm | 659806 | 248,227 | 282,820 | 274,276 | 273,520 | 322,711 | +3.4% | aerc-10 |
| tawikisource.xml | 25165824 | 2,112,972 | 2,292,345 | 2,601,168 | 2,594,552 | 4,474,391 | -11.6% | bsc-b48-e2 (level 10 +3.6%) |
| typescript.js | 9066411 | 793,641 | 1,113,809 | 1,111,652 | 1,107,760 | 1,637,912 | +0.5% | aerc-10 |
| yeast.fna | 12310392 | 3,161,500 | 3,463,268 | 3,343,132 | 3,344,012 | 3,965,130 | +3.6% | bzip3-b48 (level 10 +0.4%) |
| yeast.gff | 12464547 | 626,722 | 1,145,271 | 1,152,376 | 1,145,480 | 2,220,488 | -0.0% | aerc-10 |

Where it loses:

* **Level 12 against the better xz of each file:** larger on 15 of 29, smaller on 14. northwind.db alone costs 1,374,551 bytes, more than the whole gap of 894,375. Then countries.geojson, pywin32.tar, numpy-arm64.tar and openblas.tar: databases, binaries, source trees, GeoJSON.
* **Level 12 against other block sorters:** bzip3, kanzi and bsc are all smaller in total.
* **Level 10:** smallest of the measured rows on 19 of 29 files; the other ten are marked in the table. The largest losses are elwikibooks.xml (+6.8%) and tawikisource.xml (+3.6%). Prediction R21 expected losses only on tables and float data; there are also losses on text, wiki XML, images, a genome, model weights and Windows binaries.

## Typed data (C8)

The lead's rows (bench/results/raw/rc2/numeric) are the basis. I repeated eight codecs on three of the four files (`R/typed-check`): every untrained row is equal to the byte. Trained rows differ by up to 2.0%, since training is limited by time.

| file | aerc-10 | aerc-12 | best rival (lead's row; mine) |
|---|--:|--:|---|
| sao | 4,678,364 | 4,864,267 | OpenZL sao, trained: **2,279,772; 2,303,658**. Untrained: 3,513,048 |
| radar (sar32bit.dat) | 305,908 | 328,890 | OpenZL u32, trained: **293,821; 293,546** |
| x-ray | 3,657,993 | 3,863,196 | bzip3: **3,657,083** (not repeated) |
| mr (not repeated) | **2,118,179** | 2,240,214 | bzip3: 2,119,990 |

On sao a codec that knows the record layout needs half the bytes.

## R23

The corrected text holds. From the lead's sessions I get 3.468 CPU s for the cheapest choice of BWT files, 5.14 with LZA, 0.64 s on eight equivalents, 16% above gzip's 0.555 s. Each of enwik8, webster and nci saves more than the slack of 611,807 bytes, so C1 on general does fail without any one of them.
My own sweep (medians of 7, load about 23, so slower throughout) also shows little gain beyond four to six threads. That memory is the limit remains the assumption the text says it is. R23 is an argument about this decoder on this machine, not a proof that C1 and C3 exclude each other.

## Numbers that disagree with the documents of the tag

* README, level 12: "slightly smaller than xz -9e" is true on general, false on holdout2. "About 220 MB/s on ten cores": I measured 119 MB/s on general and 169 on holdout2, under load.
* README, level 10: "31.0 s of 36.0" was not reproduced (above). "0.4 GiB to encode" and "up to 0.6 GiB": I saw 688 MiB with one thread and 1,173 MiB with default threads on holdout2.
* bench.c does not quote project names. The comma in the entry for horsehead.fits shifts the columns of that row, so the summary printed by session.sh for holdout2 is wrong (it shows "bad 10" and wall times in the millions). The raw rows are right. My tables read the columns from the right.
* The plan says libaec only pads. With 16-bit samples its tool also gets the last byte wrong on four files of odd length.

## Not checked

* No quiet machine, one computer, Apple Silicon only. No timing on Linux or x86.
* aerc-10 with default threads was timed and measured for memory in one run on holdout2 only, and not on general.
* The typed rows of the other codecs, and mr, are the lead's alone. The cause of the memory limit in R23 was not isolated.

## Deviations

* My first hash check used the wrong column and compared nothing; I repeated it properly while the first size runs were already going. All 29 were equal.
* Size runs overlapped with each other and with the lead's thread sanitizer. Their times are not used for any verdict. The timing sessions ran after both had ended.
* The C5 repeats and the control are additions to the plan. In the harness rounds the packed files were made beforehand; their total is the same 67,195,170 bytes.
* The lead committed most of `R` (857e381) while I was still working. src, include, reference, tests, Makefile, FORMAT.md and both RC2 plans are the same there as in the tag.
