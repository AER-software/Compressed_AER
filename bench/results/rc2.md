# RC2 results

## Candidate 6 (tag `rc2-candidate6`), 2026-12-25

Criteria: bench/RC2_PROTOCOL.md. All numbers by the independent auditor (audit/RC2-candidate6.md, with every file, memory and the typed data). Raw rows: bench/results/raw/holdout4.

Sealed holdout4, opened once: 28 files, 397,712,702 bytes.

| codec | bytes | against the better LZMA2 row |
|---|--:|--:|
| **aerc level 10** | **101,764,390** | **-7.4%** |
| bzip3 -b 48 | 107,014,884 | -2.6% |
| kanzi level 7 | 107,464,371 | -2.2% |
| bsc -b48 -e2 | 107,913,862 | -1.8% |
| **aerc level 12** | **108,798,260** | **-1.0%** |
| xz -9e | 109,853,940 | 0 |
| xz lc=4, 128 MiB | 109,892,516 | +0.0% |
| brotli 11 | 110,505,572 | +0.6% |
| 7z PPMd o8 | 112,117,687 | +2.1% |
| zstd -19 | 113,731,086 | +3.5% |
| OpenZL, lz profile trained on the file, 2 min | 122,671,975 | +11.7% |
| OpenZL serial | 129,398,871 | +17.8% |
| gzip -6 | 135,284,020 | +23.1% |
| libaec, 8 bit | 347,232,254 | |

Level 12 is smaller than the better xz on 13 of 28 files, and three other codecs are smaller in total. General: 71,709,103 bytes, 2.81% below xz -9e.

Time: five alternating runs, sums of medians, load 3.5 to 8.7.

| set | codec | encode wall | encode CPU | decode wall | decode CPU | RAM MiB |
|---|---|--:|--:|--:|--:|--:|
| general | aerc 12 | 8.09 s | 48.09 | 0.847 s | 4.409 | 1594 / 174 |
| | aerc 12, one thread | 31.58 | 31.45 | 3.545 | 3.486 | 686 / 174 |
| | gzip -6 | 8.50 | 8.46 | 0.473 | 0.453 | 2 / 1 |
| | libdeflate -6 | 3.01 | 2.98 | 0.455 | 0.420 | 132 / 132 |
| | Deflate-6 on all cores | 0.61 | 3.59 | 0.227 | 0.506 | 137 / 132 |
| holdout4 | aerc 12 | 12.14 | 78.21 | 0.794 | 3.603 | 1371 / 128 |
| | aerc 12, one thread | 54.81 | 54.68 | 2.761 | 2.720 | 579 / 124 |
| | gzip -6 | 10.99 | 10.95 | 0.493 | 0.475 | 2 / 1 |
| | libdeflate -6 | 3.26 | 3.23 | 0.520 | 0.493 | 48 / 47 |
| | Deflate-6 on all cores | 0.69 | 3.91 | 0.215 | 0.611 | 51 / 47 |

Level 10 on general: 67,150,199 bytes, decode 23.2 s of CPU (limit 36.0). Against Deflate with as many threads, level 12 takes 13 and 18 times the encoding time and 3.7 times the decoding time.

## Candidate 5 (tag `rc2-candidate5`), superseded

Criteria: bench/RC2_PROTOCOL.md. All numbers by the independent auditor (audit/RC2-candidate5.md, with every file, memory and the typed data). Raw rows: bench/results/raw/holdout3.

Sealed holdout3, opened once: 29 files, 373,459,544 bytes.

| codec | bytes | against the better LZMA2 row |
|---|--:|--:|
| **aerc level 10** | **78,851,328** | **-10.4%** |
| bsc -b48 -e2 | 87,203,649 | -1.0% |
| **aerc level 12** | **87,764,522** | **-0.3%** |
| bzip3 -b 48 | 87,821,235 | -0.3% |
| kanzi level 7 | 87,853,311 | -0.2% |
| xz -9e | 88,049,240 | 0 |
| xz lc=4, 128 MiB | 88,426,620 | +0.4% |
| brotli 11 | 89,631,072 | +1.8% |
| 7z PPMd o8 | 91,781,631 | +4.2% |
| zstd -19 | 94,080,116 | +6.8% |
| OpenZL, lz profile trained on the file, 2 min | 103,965,035 | +18.1% |
| OpenZL serial | 112,447,279 | +27.7% |
| gzip -6 | 118,836,007 | +35.0% |
| libaec, 8 bit | 322,098,057 | |

The lead of level 12 is not a general one: it is smaller than the better xz on 13 of 29 files, and minilm.safetensors alone brings more than the whole difference. In random draws of 29 of these files it wins 55% of the time.

Time: five alternating runs, sums of medians, load 3 to 9.

| set | codec | encode wall | encode CPU | decode wall | decode CPU | RAM MiB |
|---|---|--:|--:|--:|--:|--:|
| general | aerc 12 | 10.36 s | 43.38 | 0.851 s | 4.353 | 1745 / 174 |
| | aerc 12, one thread | 32.55 | 32.47 | 3.340 | 3.310 | 756 / 174 |
| | gzip -6 | 8.27 | 8.24 | 0.453 | 0.436 | 2 / 1 |
| | libdeflate -6 | 2.93 | 2.91 | 0.423 | 0.396 | 132 / 132 |
| | Deflate-6 on all cores | 0.57 | 3.57 | 0.169 | 0.497 | 137 / 132 |
| holdout3 | aerc 12 | 17.83 | 80.86 | 0.810 | 3.298 | 1473 / 122 |
| | aerc 12, one thread | 63.55 | 63.42 | 2.653 | 2.610 | 610 / 114 |
| | gzip -6 | 13.28 | 13.24 | 0.513 | 0.487 | 2 / 1 |
| | libdeflate -6 | 3.47 | 3.42 | 0.493 | 0.457 | 47 / 46 |
| | Deflate-6 on all cores | 0.75 | 4.20 | 0.229 | 0.575 | 51 / 47 |

The machine was calmer than in the trial of candidate 3 below, so seconds must not be compared between the two. On general level 12 takes 71,709,103 bytes, 2.81% below xz -9e (73,780,732). Level 10: 67,150,199 bytes, decode 23.6 s of CPU (limit 36.0).

# Candidate 3, superseded

Candidate: tag `rc2-candidate3`. Criteria: bench/RC2_PROTOCOL.md. Verdicts: audit/RC2.md (independent auditor). Raw rows: bench/results/raw/holdout2, bench/results/raw/rc2.

## Sealed holdout2, opened once: 29 files of 20 kinds, 336,964,288 bytes

| codec | bytes | against the better LZMA2 row |
|---|--:|--:|
| **aerc level 10** | **60,744,417** | **-14.5%** |
| bzip3 -b 48 | 69,378,123 | -2.3% |
| kanzi level 7 | 69,648,000 | -1.9% |
| bsc -b48 -e2 | 70,328,586 | -1.0% |
| xz lc=4, 128 MiB | 71,006,228 | 0 |
| xz -9e | 71,100,160 | +0.1% |
| **aerc level 12** | **71,900,603** | **+1.3%** |
| brotli 11 | 72,340,840 | +1.9% |
| 7z PPMd o8 | 74,354,033 | +4.7% |
| zstd -19 | 76,445,474 | +7.7% |
| OpenZL, lz profile trained on the file, 2 min | 86,722,231 | +22.1% |
| OpenZL serial | 93,642,176 | +31.9% |
| gzip -6 | 99,191,305 | +39.7% |
| libaec, 8 bit | 290,233,064 | |

OpenZL and libaec are made for typed data, not for this use; for that see below. Every aerc file came back exactly. Level 10 needs 72 s of CPU to decode this set; it is a format for storage.
Level 12 loses most on northwind.db (+23.8% against xz -9e), openblas.tar (+27.3%) and countries.geojson (+18.4%), where LZA blocks are chosen; it wins on text, tables and climate data.

## Time: five alternating runs, sums of medians, load 11 to 18

| set | codec | encode wall | encode CPU | decode wall | decode CPU | RAM MiB |
|---|---|--:|--:|--:|--:|--:|
| general | aerc 12 | 18.47 s | 33.74 | 2.635 s | 6.224 | 1214 / 174 |
| | aerc 12, one thread | 29.44 | 21.44 | 6.031 | 4.573 | 453 / 174 |
| | gzip -6 | 12.17 | 9.70 | 0.691 | 0.533 | 2 / 1 |
| | libdeflate -6 | 4.49 | 3.53 | 0.624 | 0.494 | 132 / 132 |
| | Deflate-6 on all cores | 1.66 | 4.64 | 0.364 | 0.609 | 137 / 132 |
| holdout2 | aerc 12 | 21.25 | 38.89 | 1.996 | 5.106 | 797 / 154 |
| | aerc 12, one thread | 27.88 | 22.93 | 4.294 | 3.597 | 378 / 138 |
| | gzip -6 | 13.04 | 10.99 | 0.618 | 0.509 | 2 / 1 |
| | libdeflate -6 | 3.94 | 3.35 | 0.604 | 0.480 | 35 / 35 |
| | Deflate-6 on all cores | 1.42 | 4.44 | 0.354 | 0.586 | 38 / 35 |

The owner's programs took about six cores during these runs. When they had stopped, the developer repeated general with the same build (five alternating runs, load 7 to 12, raw rows in raw/rc2/quiet-general):

| codec | encode wall | encode CPU | decode wall | decode CPU |
|---|--:|--:|--:|--:|
| aerc 12 | 9.96 s | 28.22 | 1.312 s | 5.103 |
| gzip -6 | 9.88 | 8.88 | 0.602 | 0.492 |
| Deflate-6 on all cores | 0.87 | 3.92 | 0.224 | 0.542 |

So encoding is level with gzip -6 on general at best ("not separable"), never faster by a margin; decoding is 2.2 to 3.8 times slower.

## Level 10 on general: decode CPU, limit 36.0 s

| who | load | seconds |
|---|---|---|
| auditor, 19 readings | 9 to 20 | 34.1, and eighteen between 42.1 and 58.2 |
| developer afterwards, five runs in a row, all shown | 4.6 to 6.7 | 30.3 30.6 30.8 30.8 30.9 |

RC1 needed 92.6 s. The limit holds on a calm machine and not on a crowded one.

## Typed data (R19): mr, sao, x-ray and the 32-bit radar file of CCSDS 121

| file | aerc 10 | aerc 12 | OpenZL, best | libaec, best | best other |
|---|--:|--:|--:|--:|--:|
| sao | 4,678,364 | 4,864,267 | **2,279,772** (sao profile, trained; 3,513,048 untrained) | 7,322,220 | xz -9e 4,425,664 |
| mr | **2,118,179** | 2,240,214 | 2,418,854 | 2,470,114 | bzip3 2,119,990 |
| x-ray | 3,657,993 | 3,863,196 | 3,711,106 | 3,784,220 | **bzip3 3,657,083** |
| radar | 305,908 | 328,890 | **293,821** | 812,282 | bsc 309,312 |

Where the record layout is known, a codec that uses it needs half the bytes of this one.
