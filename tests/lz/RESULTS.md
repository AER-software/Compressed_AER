# LZ block codec: measurements

Apple M2 Pro, Apple clang 21.0.0, `-O2`, 2026-12-23. Sizes are exact and deterministic. Speeds are CPU
time from single runs on a machine shared with other jobs (load average 5 to 30): exploratory only.

Data: worker B's `dev-smoke` (6 files, 12,569,069 bytes) and `train` (17 files, 79,667,908 bytes; it
contains the dev-smoke files). Both were used for tuning, so nothing here is evidence of generalization.
The sealed holdout was not opened.

Tool: `tests/lz/tools/ablate.c`. It decodes every block and compares it with the input, and it counts 7
bytes per block for the header. Build and use:

    cc -O2 -Iinclude -Isrc -isystem third_party/xxhash tests/lz/tools/ablate.c \
       src/aer.c src/lz/*.c src/entropy/*.c -o ablate
    ./ablate WLOG BLOCK_KIB HASH_LOG CHAIN_LOG DEPTH NICE LAZY ARRIVALS PASSES FILE...

## Totals

| | dev-smoke | train |
|---|---:|---:|
| level 6 | 1,093,135 | 5,885,799 |
| level 7 | 1,078,570 | 5,795,510 |
| level 8 | 1,073,700 | 5,756,265 |
| level 9 | 1,068,564 | 5,738,073 |
| zstd -19 (train: --long=27) | 1,086,659 | 5,775,478 |
| xz -9e | 1,012,704 | 5,470,088 |

Level 9 is 1.7% (dev-smoke) and 0.6% (train) smaller than zstd -19, and 5.5% and 4.9% larger than xz -9e.
xz is smaller on every one of the 17 files. zstd is smaller than level 9 on 5 files (apache.log,
ghe-a.jsonl, ghe-b.jsonl, linux.log, lua.tar). dev-smoke uses window 2^23; train uses 2^27 for level 9 and 2^24 for 6-8.

Levels 6-9 need the frame layer to call `aer_lz_split` (`tests/lz/tools/frame-split.patch`). Without it
level 9 gives 1,093,726 on dev-smoke. Levels 1, 3 and 5 through `aerc bench` with 256 KiB blocks give
1,488,428, 1,276,658 and 1,169,938.

## Parsers

dev-smoke, window 2^23. All use depth 256 and nice 512; the first three use the hash chain, the others the
binary tree. "Extra" are the raw extra bits. Bytes:

| parser | total | literals | LL | ML | OF | extra | tables | MiB/s |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| greedy | 1,260,835 | 350,298 | 69,708 | 187,074 | 242,313 | 404,813 | 5,884 | 19 |
| lazy, 1 step | 1,179,339 | 404,336 | 75,432 | 162,072 | 204,730 | 325,922 | 6,091 | 12 |
| lazy, 2 steps | 1,159,699 | 439,280 | 78,501 | 151,849 | 187,260 | 295,933 | 6,117 | 11 |
| price DP, 1 pass, 1 state | 1,118,882 | 371,280 | 77,017 | 156,649 | 204,055 | 303,107 | 6,016 | 3.5 |
| price DP, 3 passes, 1 state | 1,106,288 | 369,707 | 75,005 | 153,376 | 199,642 | 301,767 | 6,032 | 2.2 |
| price DP, 3 passes, 6 states | 1,093,726 | 407,283 | 67,846 | 147,279 | 185,511 | 278,979 | 6,068 | 1.4 |
| + splitting, 1 state | 1,078,281 | 395,915 | 70,192 | 139,417 | 175,614 | 280,886 | 14,080 | 1.7 |
| + splitting, 6 states (level 9) | 1,068,564 | 425,616 | 64,198 | 135,768 | 165,633 | 260,903 | 14,250 | 0.9 |
| + splitting, 6 states, 8 passes | 1,067,870 | 428,013 | 63,755 | 135,479 | 164,888 | 259,355 | 14,160 | 0.6 |

In the one-pass row the prices come from the previous block (guesses for the first one).

Exactness: with fixed prices, on 1,500 random inputs of 4-15 bytes, the parser reaches the brute-force
optimum on 1,499 with one state per position and on all 1,500 with two or more (`tests/lz/oracle.c`). On
real data it is approximate: states beyond the limit and lengths between 17 and (longest - 6) are dropped.

## Match finders

Share of positions in one 4,000-byte synthetic input where the finder returns the longest match of at least
4 bytes, against exhaustive search (`tests/lz/oracle.c`):

| depth | hash chain | binary tree |
|---:|---:|---:|
| 4 | 68.15% | 80.40% |
| 16 | 89.65% | 100% |
| 64 | 96.76% | 100% |
| 256 | 96.85% | 100% |

The chain search returns the best estimated gain, not the longest match, so 100% is not its aim. Whenever the
tree found the longest match, it was also the nearest one of that length.

## Block size

Fixed blocks, hash chain, dev-smoke bytes:

| level settings | 64 KiB | 128 KiB | 256 KiB |
|---|---:|---:|---:|
| 1 | 1,484,977 | 1,481,437 | 1,483,481 |
| 3 | 1,265,010 | 1,264,115 | 1,266,967 |
| 5 | 1,164,159 | 1,165,152 | 1,169,876 |

Suggested defaults: 128 KiB for levels 1-5, 256 KiB with splitting for 6-9.

## What is left

The level 9 parse of dev-smoke, priced with ideal coders (estimates, not implemented). Adaptive figures
include learning cost and carry over from file to file:

| stream | now (prefix codes) | estimate |
|---|---:|---:|
| all four symbol streams, static order 0 per block | 791,215 | 780,699 (tables not counted) |
| literals, adaptive order 0 | 425,616 | 430,984 |
| literals, by previous byte; after a match by the byte at the last distance | 425,616 | 412,668 |
| ML by offset class | 135,768 | 139,293 |
| OF by LL and previous ML | 165,633 | 168,160 |

A perfect order-0 coder saves about 1.0% of the total. The literal contexts save about 1.7% against adaptive
order 0. The contexts tried for LL, ML and OF gain nothing. Together this explains at most about half of the
distance to xz -9e; the rest is not explained by these measurements.

## Failures found

- False matches at levels 6-9, committed in 50c3b77 and fixed in 384d3d2: positions entered the tree before the
  bytes that order it were known. Payloads were valid but decoded to wrong bytes. Found on openstack.log; the
  smaller test set had missed it. `test_regions` in `oracle.c` covers it.
- Path costs wrapped below zero and crashed the parser with pruning. Fixed; it was found by `lz.c`.
- Averaging prices between passes, more than 3 passes, deeper searches and a longer reach for 3-byte matches
  each changed the total by less than 0.5%, or made it worse, and were dropped.

## Limits

- Level 9 speed depends on the data: 0.96 MiB/s over train, but 0.47 MiB/s on openstack.log.
- `aer_encoder_memory` for level 9 at window 2^27 is 822 MiB. The tree holds the last 2^26 positions, so older
  matches in larger windows are not found.
- Tested on this machine only.
