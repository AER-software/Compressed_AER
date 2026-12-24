# RC2 results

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

OpenZL and libaec are made for typed data, not for this use; for that see below. Every aerc file came back exactly.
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

A session of the developer (R15, load 10-13) had encoding level with gzip -6 (9.91 s against 9.67). The auditor's session does not confirm it: with other programs taking the cores, a codec on ten threads suffers more than one on a single thread.

## Typed data (R19): mr, sao, x-ray and the 32-bit radar file of CCSDS 121

| file | aerc 10 | aerc 12 | OpenZL, best | libaec, best | best other |
|---|--:|--:|--:|--:|--:|
| sao | 4,678,364 | 4,864,267 | **2,279,772** (sao profile, trained; 3,513,048 untrained) | 7,322,220 | xz -9e 4,425,664 |
| mr | **2,118,179** | 2,240,214 | 2,418,854 | 2,470,114 | bzip3 2,119,990 |
| x-ray | 3,657,993 | 3,863,196 | 3,711,106 | 3,784,220 | **bzip3 3,657,083** |
| radar | 305,908 | 328,890 | **293,821** | 812,282 | bsc 309,312 |

Where the record layout is known, a codec that uses it needs half the bytes of this one.
