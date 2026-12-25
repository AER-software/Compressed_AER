# RC2, fifth candidate: audit

Tag `rc2-candidate5`, clean clone in scratch/audit5/repo, macOS 26.6.2, Apple clang 21, M2 Pro, 10 cores, 16 GiB, 2026-12-25, 00:39 to 02:45. I did not write the codec. Plan: bench/RC2_FREEZE.md.
Raw rows and logs: scratch/audit5/raw (`R` below). My programs: scratch/audit5/own.

**The goal is not met: level 12 passes C1 and misses C2 and C3 on both sets, in wall time and in the strict reading.** Step 1 passed: the five defects of candidate 4 are repaired and I found no new one that loses data, corrupts memory or breaks a limit.

The tag has two commit hashes. My clone has 8d401c1. The developer rewrote the history at about 00:52, after I had cloned, and the tag is now 40cc7d1. Both commits have the tree 014a0676a0882de6484aabda3c5ebde5bdd8b48e, so the content is the same. DECISIONS.md, row 37, says so too.

## Verdicts, misses first

| | Verdict | Number | Command |
|---|---|---|---|
| C2 encode against gzip -6 | **missed, wall and strict** | wall: general 10.36 s against 8.27 (+25%), holdout3 17.83 against 13.28 (+34%). Strict: 32.47 CPU s against 8.24 (3.9 times), 63.42 against 13.24 (4.8 times) | S |
| C3 decode against gzip -6 | **missed, wall and strict** | wall: general 0.851 s against 0.453 (1.9 times), holdout3 0.810 against 0.513 (1.6 times). Strict: 3.310 CPU s against 0.436 (7.6 times), 2.610 against 0.487 (5.4 times) | S |
| C1 smaller than LZMA2 | **met on both**, narrowly on holdout3 | holdout3: 87,764,522 against 88,049,240 of xz -9e (-0.32%; xz-lc4-d128m 88,426,620). general: 71,709,103 against 73,780,732 (-2.81%; 74,153,316) | Z |
| C4 level 10 on developer data | met, by 0.02 points | RC1 holdout 7,702,945 against 10,084,464: 23.62% smaller, 23.6% needed. val 5,656,368, equal to RC1 to the byte | Z |
| C5 decode CPU of level 10 on general | **met** | 23.6 CPU s (limit 36.0; five runs: 24.1 23.8 23.2 24.4 23.5) and 67,150,199 bytes (limit 67,361,665), load 2 to 5 | S with aerc-10 |
| C6 exactness | met within what was tested | step 1 below; every aerc round trip on every set was exact | step 1 |
| C7 memory | met | highest decoder peak 193 MiB (limit 256); all rows below | S, Z |
| C8 OpenZL and libaec | met (a measuring duty). The codec loses clearly on some typed data | see "Typed data" | Z |

* S = `bash bench/session.sh 5 MANIFEST DATA OUT bench/codecs_rc2.txt aerc-12 gzip-6 libdeflate-6 pdeflate-6 aerc-12-T1`. Z = `bash bench/run.sh MANIFEST DATA OUT CODECS JOBS`. The scripts I ran: time.sh, sizes.sh, trained.sh, chain.sh.
* C1 to C3 are therefore not met together. **C4 does not hold for the configuration of C1 to C3 either:** level 12 takes 11,374,395 bytes on the RC1 holdout, 12.8% more than xz-lc4-d64m, and 7,694,052 on val.
* No comparison of C2 or C3 is within the 10% of "not separable". In each of the five rounds on both sets level 12 was slower than gzip in both directions.

### How firm C1 on holdout3 is

* The gain is 284,718 bytes. minilm.safetensors alone brings 1,038,053 and poker.csv 345,508: without either one, level 12 would be larger in total.
* Level 12 is smaller than the better xz of the file on 13 of 29 files. Drawing 29 files at random with replacement, it wins the total in 55% of 20,000 draws (92% on general) (sens.py).
* So the criterion is met on this set as written. It is not evidence that level 12 beats LZMA2 on such data in general; there the two are about level.

## Time: five alternating runs, sums over files of the medians

One process at a time, 1-minute load 3 to 9, no measurement of mine beside them. The machine was much calmer than in the audit of candidate 3, so the seconds of the two audits must not be compared.

| set | codec | encode wall | encode CPU | decode wall | decode CPU | peak RSS MiB, encode / decode |
|---|---|--:|--:|--:|--:|--:|
| general | **aerc-12** | 10.36 | 43.38 | 0.851 | 4.353 | 1745 / 174 |
| | aerc-12-T1 | 32.55 | 32.47 | 3.340 | 3.310 | 756 / 174 |
| | gzip-6 | 8.27 | 8.24 | 0.453 | 0.436 | 2 / 1 |
| | libdeflate-6 | 2.93 | 2.91 | 0.423 | 0.396 | 132 / 132 |
| | pdeflate-6 (Deflate on all cores) | 0.57 | 3.57 | 0.169 | 0.497 | 137 / 132 |
| holdout3 | **aerc-12** | 17.83 | 80.86 | 0.810 | 3.298 | 1473 / 122 |
| | aerc-12-T1 | 63.55 | 63.42 | 2.653 | 2.610 | 610 / 114 |
| | gzip-6 | 13.28 | 13.24 | 0.513 | 0.487 | 2 / 1 |
| | libdeflate-6 | 3.47 | 3.42 | 0.493 | 0.457 | 47 / 46 |
| | pdeflate-6 | 0.75 | 4.20 | 0.229 | 0.575 | 51 / 47 |

* Strict against libdeflate -6: 11 and 19 times the encode CPU, 8.4 and 5.7 times the decode CPU. Against Deflate with as many threads: 18 and 24 times the encode wall time, 5.0 and 3.5 times the decode wall time.
* By file, level 12 encodes faster than gzip on 4 of 24 and 6 of 29, and decodes faster on 3 of 24 and 6 of 29.
* The plan expected C2 missed by 30 to 80% and C3 by a factor of 1.8 to 2.5. general came out better on C2 (+25%), holdout3 on C3 (1.6).

## Step 1: the defects of candidate 4

| | State | My check |
|---|---|---|
| D1 wrong content above 64 MiB | repaired | The old cases (chunk.c, chunkk.c) are right. force.c drives the whole level 10 encoder over 64 MiB with LZA blocks swapped in by force: in five of six contents 66 of 67 blocks code differences, the one at the border does not, and all decode with 1 and 10 threads. Also with 20 swaps and unknown size (R/d1-forced.log) |
| D2 frames from a pipe refused | repaired | Five contents of 17 to 70 MB from a pipe, among them both old cases: exact with default limits, 1 and 10 threads. Arithmetic over all sizes (mem.c): history, tables, ring and payload of a level 10 frame with swapped blocks need at most 266,689,911 of 268,435,456 bytes |
| D3 quadratic index | repaired | Old hostile content: 4 MB 0.25 CPU s (was 104), 16 MB 1.2 s, within 10% of the same records shuffled. By reading: a part is cut badly at most nine times before the heap sort takes over. 23 further contents of 8 MiB (periods, near copies, runs, counters): at most 3.7 CPU s at level 12 and 6.8 at level 10 |
| D4 `make sanitize` | repaired | runs to the end, exit 0 |
| D5 32-bit counters | repaired, by reading | they have 64 bits; I did not run a frame that long |

What else passed:

* Build without warnings. `make test`, `make test-reference`, `make test-math`: exit 0.
* Ring attack (ring.c, new seeds): 400 cases plain, 120 with address and undefined-behaviour sanitizers, 60 with the thread sanitizer, up to 8 decodes each: 0 bad, no race reported.
* Damage aimed at the headers of real frames, with sanitizers (dmg.c): 1,125 cases, all refused, 0 bad.
* Failing allocations at levels 10 and 12 with sanitizers: 535 points, no leak, no wrong status.
* Level 12 on five files: same bytes with 1 to 16 and 40 threads, exact with 0 to 16 and 40 decoder threads. The least memory limit for one thread also suffices for 2 to 16.
* The independent decoder reads levels 10 and 12 of eight files. Candidates 3 and 4 read the frames of this one, and it reads theirs, except one level 10 frame that candidates 3 and 4 both wrote from a pipe: that is their D2, not a defect of this candidate.

## Sealed holdout3

Opened once, 2026-12-25 01:35:11 +0200, after step 1 had passed. All 29 hashes and sizes equal manifests/holdout3.csv. Nothing was written there; the mode is now 500.

| codec | bytes | against the better LZMA2 | peak RSS MiB, encode / decode | exact |
|---|--:|--:|--:|---|
| aerc-10, default threads | 78,851,328 | -10.4% | 1712 / 132 | 29 |
| aerc-10 | 78,851,328 | -10.4% | 797 / 132 | 29 |
| bsc-b48-e2 | 87,203,649 | -1.0% | 152 / 154 | 29 |
| **aerc-12** | **87,764,522** | -0.3% | 1463 / 121 | 29 |
| bzip3-b48 | 87,821,235 | -0.3% | 247 / 247 | 29 |
| kanzi-l7 | 87,853,311 | -0.2% | 167 / 167 | 29 |
| **xz-9e** | **88,049,240** | +0.0% | 282 / 26 | 29 |
| xz-lc4-d128m | 88,426,620 | +0.4% | 346 / 26 | 29 |
| brotli-11 | 89,631,072 | +1.8% | 284 / 30 | 29 |
| 7z-ppmd-o8-m192 | 91,781,631 | +4.2% | 197 / 197 | 29 |
| zstd-19 | 94,080,116 | +6.8% | 94 / 14 | 29 |
| openzl-lz-trained | 103,965,035 | +18.1% | 1632 / 123 | 29 |
| openzl-serial | 112,447,279 | +27.7% | 156 / 124 | 29 |
| gzip-6 | 118,836,007 | +35.0% | 2 / 1 | 29 |
| libaec-8 | 322,098,057 | +265.8% | 21 / 21 | 15; the other 14 come back padded, prefix exact |
| libaec-16 | 349,830,885 | +297.3% | 41 / 41 | 15; 10 padded with exact prefix; 4 of odd length lose or change the last byte |

The percentages are rounded; level 12 is 0.32% below xz -9e. OpenZL (untyped here) and libaec are not made for such files.

| file | bytes | aerc-10 | aerc-12 | xz-9e | xz-lc4-d128m | gzip-6 | level 12 to best xz | smallest of all rows |
|---|--:|--:|--:|--:|--:|--:|--:|---|
| arabidopsis.fna | 25165824 | 6,370,597 | 6,979,159 | 6,609,612 | 6,605,836 | 7,942,642 | +5.7% | bzip3-b48 (level 10 +0.7%) |
| arabidopsis.gff | 25165824 | 246,705 | 667,639 | 646,208 | 639,552 | 1,174,602 | +4.4% | aerc-10 |
| clarknet.log | 25165824 | 852,248 | 1,546,765 | 1,683,776 | 1,677,756 | 3,240,752 | -7.8% | aerc-10 |
| ecma262.html | 7830074 | 321,854 | 516,045 | 529,420 | 526,112 | 902,007 | -1.9% | aerc-10 |
| esbuild.wasm | 12144772 | 1,871,345 | 2,320,694 | 2,235,500 | 2,237,000 | 3,251,891 | +3.8% | aerc-10 |
| ffmpeg.tar | 25165824 | 2,745,559 | 3,643,488 | 3,271,152 | 3,255,148 | 4,826,192 | +11.9% | aerc-10 |
| huwikibooks.xml | 25165824 | 3,861,552 | 4,309,034 | 4,105,756 | 4,090,900 | 6,156,136 | +5.3% | bsc-b48-e2 (level 10 +2.1%) |
| hywikisource.xml | 25165824 | 3,270,330 | 3,525,994 | 3,662,736 | 3,649,780 | 5,848,486 | -3.4% | bsc-b48-e2 (level 10 +3.5%) |
| italy.geojson | 25165824 | 4,110,880 | 4,354,786 | 4,323,144 | 4,311,412 | 8,482,279 | +1.0% | aerc-10 |
| kodim08.bmp | 1179702 | 697,267 | 696,602 | 775,644 | 767,940 | 952,542 | -9.3% | kanzi-l7 (level 10 +1.4%) |
| kodim15.bmp | 1179702 | 467,717 | 512,262 | 567,176 | 563,352 | 703,458 | -9.1% | bzip3-b48 (level 10 +0.9%) |
| kodim19.bmp | 1179702 | 513,245 | 569,214 | 612,492 | 608,568 | 753,205 | -6.5% | bzip3-b48 (level 10 +1.5%) |
| kotlin.tar | 4997120 | 614,777 | 733,596 | 699,792 | 696,068 | 1,129,540 | +5.4% | aerc-10 |
| lahman.sqlite | 25165824 | 4,454,838 | 6,012,662 | 6,085,936 | 6,050,152 | 9,609,804 | -0.6% | aerc-10 |
| lxml-win.tar | 8734720 | 1,938,564 | 2,259,454 | 2,121,432 | 2,130,492 | 3,759,120 | +6.5% | aerc-10 |
| m13.fits | 2900160 | 1,241,578 | 1,296,197 | 1,353,580 | 1,355,316 | 1,647,751 | -4.2% | bzip3-b48 (level 10 +0.1%) |
| minilm.safetensors | 25165824 | 20,996,761 | 21,094,395 | 22,132,448 | 22,122,296 | 22,586,065 | -4.6% | kanzi-l7 (level 10 +0.8%) |
| mousquetaires.txt | 1450561 | 322,874 | 353,360 | 396,912 | 396,752 | 510,053 | -10.9% | 7z-ppmd-o8-m192 (level 10 +4.2%) |
| nginx.tar | 7997440 | 578,489 | 841,195 | 787,060 | 784,300 | 1,261,688 | +7.3% | aerc-10 |
| noto-devanagari.ttf | 243520 | 73,095 | 84,657 | 81,156 | 81,192 | 102,465 | +4.3% | aerc-10 |
| organ.wav | 4587112 | 3,299,942 | 3,327,678 | 3,256,964 | 3,339,820 | 3,877,810 | +2.2% | xz-9e (level 10 +1.3%) |
| owid-co2.csv | 15242657 | 2,386,881 | 3,286,899 | 3,158,244 | 3,145,156 | 4,377,540 | +4.5% | aerc-10 |
| pandas-arm64.tar | 25165824 | 4,047,248 | 4,238,145 | 4,144,660 | 4,228,596 | 7,708,699 | +2.3% | aerc-10 |
| poker.csv | 24538333 | 4,157,511 | 4,579,488 | 4,924,996 | 4,918,640 | 6,292,309 | -6.9% | bzip3-b48 (level 10 +1.2%) |
| rasm.nc | 17139868 | 7,238,615 | 7,473,480 | 7,265,008 | 7,625,576 | 8,106,240 | +2.9% | aerc-10 |
| resnet.pdf | 819383 | 703,083 | 716,215 | 708,748 | 708,556 | 717,471 | +1.1% | aerc-10 |
| sakila.db | 5791744 | 704,357 | 936,821 | 986,700 | 989,176 | 1,693,177 | -5.1% | aerc-10 |
| sanguo.txt | 1863656 | 552,602 | 587,054 | 635,380 | 634,720 | 834,213 | -7.5% | 7z-ppmd-o8-m192 (level 10 +3.8%) |
| three.js | 1981078 | 210,814 | 301,544 | 287,608 | 286,456 | 387,870 | +5.3% | aerc-10 |

* Level 12 loses most on source trees, genomes, one wiki dump and Windows binaries: ffmpeg.tar (+11.9%), nginx.tar (+7.3%), lxml-win.tar (+6.5%), arabidopsis.fna (+5.7%).
* bsc is smaller than level 12 in total; bzip3 and kanzi are 0.1% larger.
* Level 10 is the smallest of the measured rows on 17 of 29 files. The other twelve are marked in the last column.

## C7: peak memory of encoder and decoder

| configuration | set | encoder, MiB | decoder, MiB |
|---|---|--:|--:|
| level 12, ten threads | general / holdout3 | 1745 / 1473 | 174 / 122 |
| level 12, one thread | general / holdout3 | 756 / 610 | 174 / 114 |
| level 10, one thread | general / holdout3 | 1247 / 797 | 193 / 131 |
| level 10, ten threads | holdout3 | 1711 | 131 |

* Heap of the level 12 encoder on mozilla with ten threads: 2,140 MiB, announced by `aer_encoder_memory` 2,561 MiB. The announced value was never exceeded.
* bench/PROTOCOL.md allows encoders 1 GiB, RC2_PROTOCOL.md sets no limit for them. Both levels exceed 1 GiB on general.

## Typed data (C8)

| file | aerc-10 | aerc-12 | best rival |
|---|--:|--:|---|
| sao | 4,678,364 | 4,579,065 | OpenZL sao, trained: **2,273,065**; untrained 3,513,048 |
| radar (sar32bit.dat) | 305,908 | 328,890 | OpenZL u32, trained: **293,852** |
| x-ray | 3,657,993 | 3,863,196 | bzip3: **3,657,083** |
| mr | **2,118,179** | 2,240,214 | bzip3: 2,119,990 |

* All codecs of bench/codecs_typed.txt on all four files, but the trained profiles only where they fit the data (R/typed-summary.txt). Every row that does not depend on training equals the lead's row to the byte, except level 12 on sao, which changed with the parser. Trained rows differ by up to 1.0%.
* libaec pads mr and sao; the prefixes are in R/aec-typed.log.

## Numbers that disagree with the documents of the tag

* README, level 12: "0.8% smaller", "1.3% larger on the sealed mixed set", "120 to 170 MB/s", "60 to 90 per CPU second" describe candidate 3. Here: 2.8% and 0.3% smaller; 370 and 461 MB/s; 95 and 143 MB per CPU second, on a calm machine.
* **README and STATUS understate the memory of the encoder.** Level 12 "about 1.2 GiB": 1.7 GiB. Level 10 "0.4 GiB" and "up to 0.7 GiB on one thread and 1.2 GiB on ten": 1.2 GiB on one thread (general), 1.7 GiB on ten (holdout3).
* README, level 10: "31 s of the 36 s" is 23.6 s here. I did not look for the reason; the load was lower than in the developer's runs, and the bytes differ a little too.
* RC2_FREEZE.md: "-2.8% on general" is confirmed; "-5% to 0%" on holdout3 holds with -0.32%.
* Not confirmed, because not measured: the speeds of levels 1, 9 and 11 and every number of the ledger (R27 to R40).

## Not checked

* One computer, Apple Silicon only; no Linux, no x86.
* Level 10 with default threads was not timed. Its memory on ten threads was not measured on general.
* The rule for BWT blocks at level 10 from a pipe was tested with default options, not with other windows (`-w`).

## Deviations and conditions

* Size runs went four and more at a time, with load up to 76. Their times are used nowhere.
* I split OpenZL's training on holdout3 over three processes and stopped the first one when it reached files the others had. Training is limited to two minutes per file, so under this load its rows may be somewhat larger than on a free machine.
* While the typed rows ran, the developer had started thread sanitizer tests. All timings had ended before that (02:35:40).
* The C5 session is an addition to the plan: five full runs instead of one.
* For the RC1 holdout I used a copy of its manifest with another split name, because bench.c refuses the name "holdout".
* No commit, push, download or upload. scratch/b/dl-holdout was not touched. Written only below scratch/audit5, apart from temporary files.
