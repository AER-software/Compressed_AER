# Operational metrics

**Update for rc1 (contract C-0.9, 2026-12-23).** Everything below was measured on the older revision 06261d9. Since then CM blocks hold 1 MiB instead of 16, so output
starts much earlier, and mixing is about 30% cheaper. Repeated at normal priority, load about 11, median of 9:

| file | level | first byte s | total wall s | CPU s |
|---|--:|--:|--:|--:|
| caddy.tar (21 MB) | 10 / 11 | 0.22 / 0.55 | 1.61 / 3.43 | 1.42 / 3.05 |
| hpc.log (8 MB) | 10 / 11 | 0.14 / 0.17 | 1.01 / 1.23 | 0.88 / 1.10 |
| hermes.jsonl (10 MB) | 10 / 11 | 0.17 / 0.32 | 1.23 / 2.21 | 1.11 / 2.01 |

With the val totals of rc1 (5,656,368 bytes, 10.8 s; xz 7,163,948 bytes, 0.6 s) one serial restore is faster than with xz below about 1.2 Mbit/s. The conclusion stays:
level 10 is for storage, not for restore speed. The random access table was repeated with rc1 on 2026-12-24 (`ONLY=access`); the other tables below were not.

aerc revision 06261d9 (contract C-0.4 era; main has moved on). Data: val split, 16 files, 107,323,298 bytes. Run everything with
`nice -n 20 taskpolicy -b bash bench/operations.sh`. Tool: `bench/ops.c`. Raw data: `bench/results/ops/`, `bench/results/raw/ops-val/`.

**Read the clock first.** These runs were at background priority, which macOS places on efficiency cores, on a machine busy with other work. Here
decode CPU is 1.6–2.2x that of the earlier P-core runs. Compare codecs within a table, never across tables, and use P-core numbers for budgets.

## Cold restoration

Model: restore time = decode CPU seconds + 8 · bytes / bandwidth. Serial: the whole archive arrives, then decoding starts. No latency, no disk, no
overlap of download and decode; a streaming decoder would do better, up to max(transfer, decode).

## E-core, all rows from one run

| codec | bytes | decode s | 1 Mbit/s | 10 Mbit/s | 100 Mbit/s | 1000 Mbit/s |
|---|--:|--:|--:|--:|--:|--:|
| aerc-1 | 19897131 | 0.41 | 159.59 | 16.33 | 2.00 | 0.57 |
| zstd-19 | 7597422 | 0.26 | 61.04 | 6.34 | 0.87 | 0.32 |
| aerc-9 | 7479450 | 0.29 | 60.12 | 6.27 | 0.89 | 0.35 |
| brotli-11 | 7217102 | 0.31 | 58.05 | 6.08 | 0.89 | 0.37 |
| xz-lc4-d64m | 7163948 | 0.99 | 58.30 | 6.72 | 1.56 | 1.04 |
| aerc-10 | 5831117 | 32.38 | 79.03 | 37.04 | 32.84 | 32.42 |
| aerc-11 | 5568875 | 50.36 | 94.91 | 54.81 | 50.80 | 50.40 |

Break-even Mbit/s: the row's codec restores faster than the column's below this bandwidth.

| denser \ faster | aerc-1 | zstd-19 | aerc-9 | brotli-11 | xz-lc4-d64m | aerc-10 | aerc-11 |
|---|--:|--:|--:|--:|--:|--:|--:|
| aerc-1 |  |  |  |  |  |  |  |
| zstd-19 | always |  |  |  |  |  |  |
| aerc-9 | always | 32.5 |  |  |  |  |  |
| brotli-11 | always | 60.9 | 99.9 |  |  |  |  |
| xz-lc4-d64m | 176.8 | 4.8 | 3.6 | 0.6 |  |  |  |
| aerc-10 | 3.5 | 0.4 | 0.4 | 0.3 | 0.3 |  |  |
| aerc-11 | 2.3 | 0.3 | 0.3 | 0.3 | 0.3 | 0.1 |  |

## P-core, from the earlier raw files

| codec | bytes | decode s | 1 Mbit/s | 10 Mbit/s | 100 Mbit/s | 1000 Mbit/s |
|---|--:|--:|--:|--:|--:|--:|
| zstd-19 | 7597422 | 0.14 | 60.92 | 6.22 | 0.75 | 0.20 |
| brotli-11 | 7217102 | 0.15 | 57.89 | 5.93 | 0.73 | 0.21 |
| xz-lc4-d64m | 7163948 | 0.61 | 57.92 | 6.34 | 1.18 | 0.67 |
| aerc-10 | 5831117 | 14.72 | 61.37 | 19.38 | 15.18 | 14.76 |
| aerc-11 | 5568875 | 27.40 | 71.95 | 31.86 | 27.85 | 27.45 |

Break-even Mbit/s: the row's codec restores faster than the column's below this bandwidth.

| denser \ faster | zstd-19 | brotli-11 | xz-lc4-d64m | aerc-10 | aerc-11 |
|---|--:|--:|--:|--:|--:|
| zstd-19 |  |  |  |  |  |
| brotli-11 | 202.8 |  |  |  |  |
| xz-lc4-d64m | 7.3 | 0.9 |  |  |  |
| aerc-10 | 1.0 | 0.8 | 0.8 |  |  |
| aerc-11 | 0.6 | 0.5 | 0.5 | 0.2 |  |

- **For one restore, level 10 pays off only on very slow links.** On a P-core it beats xz below 0.8 Mbit/s and zstd -19 below 1.0. At 100 Mbit/s it takes
  15 s against 1.2 s for xz. Its case is storage, or many transfers per decode, not restore speed.
- Level 11 beats level 10 only below 0.2 Mbit/s.
- Level 9 sits with brotli and zstd: smaller than zstd -19, larger than xz and brotli-11, decode about 3x cheaper than xz. At 10 and 100 Mbit/s those three
  are within 5% of each other, so the choice among them is not a restore-time question.
- The P-core table has no aerc level 1 or 9: no such run exists. Its aerc rows come from revision 1c56245, with identical total sizes.

## Time to first output byte

`ops first 9 FILE DECODER`: archive on stdin, stdout to a pipe, median wall time of 9 runs, process start included.

| file | codec | first byte s | total wall s | CPU s |
|---|---|--:|--:|--:|
| caddy.tar | aerc-1 | 0.0103 | 0.1044 | 0.0812 |
| caddy.tar | aerc-9 | 0.0062 | 0.0421 | 0.0319 |
| caddy.tar | aerc-10 | 6.0749 | 6.7955 | 5.6229 |
| caddy.tar | aerc-11 | 12.3049 | 13.5441 | 8.4974 |
| caddy.tar | xz-lc4-d64m | 0.0133 | 0.2227 | 0.1076 |
| caddy.tar | zstd-19 | 0.1160 | 0.7632 | 0.0365 |
| caddy.tar | brotli-11 | 0.0913 | 0.1360 | 0.0339 |
| hpc.log | aerc-1 | 0.3018 | 2.1117 | 0.0208 |
| hpc.log | aerc-9 | 0.0090 | 0.0254 | 0.0161 |
| hpc.log | aerc-10 | 5.7612 | 5.7685 | 2.2078 |
| hpc.log | aerc-11 | 3.4705 | 3.4898 | 2.6185 |
| hpc.log | xz-lc4-d64m | 0.0092 | 0.0797 | 0.0614 |
| hpc.log | zstd-19 | 0.0092 | 0.0180 | 0.0153 |
| hpc.log | brotli-11 | 0.0207 | 0.0249 | 0.0180 |
| hermes.jsonl | aerc-1 | 0.0063 | 0.0337 | 0.0236 |
| hermes.jsonl | aerc-9 | 0.0094 | 0.0493 | 0.0206 |
| hermes.jsonl | aerc-10 | 4.5246 | 4.5312 | 3.1704 |
| hermes.jsonl | aerc-11 | 6.7102 | 6.7207 | 5.1566 |
| hermes.jsonl | xz-lc4-d64m | 0.0086 | 0.0916 | 0.0674 |
| hermes.jsonl | zstd-19 | 0.0105 | 0.0223 | 0.0190 |
| hermes.jsonl | brotli-11 | 0.0271 | 0.0324 | 0.0214 |

- The LZ levels and the rivals start within about 0.1 s. Levels 10 and 11 deliver nothing until 89–100% of the total time has passed: a block is written
  only when all of it is decoded, and at these file sizes the first block is nearly everything. Smaller `-b` is the only remedy today.
- Wall times are noisy where they exceed CPU by much: hpc.log aerc-1 (2.1 s wall, 0.02 s CPU) and caddy zstd-19 are scheduling, not codec cost.

## Random access

Independent groups: `aerc -b B -r 1`, `xz --block-size=B`, one zstd -19 frame per B bytes. 10,000 uniform reads of 4 KiB or 64 KiB. "Read" is
compressed bytes fetched per byte wanted; "decoded" is bytes decoded per byte wanted, stopping at the end of the request (whole groups are fetched). Index
cost is not included: aerc has no index, so a reader must first walk the block headers; plain zstd frames have none either; xz has one.
All full files round-tripped, and 20 random groups per aerc file were decoded alone and compared.

| file | codec | B KiB | groups | compressed | read 4K | decoded 4K | read 64K | decoded 64K |
|---|---|--:|--:|--:|--:|--:|--:|--:|
| caddy.tar | aerc-10 | 64 | 324 | 4147558 | 3.3 | 9.0 | 0.4 | 1.5 |
| caddy.tar | aerc-9 | 64 | 396 | 4636041 | 3.4 | 8.5 | 0.4 | 1.5 |
| caddy.tar | xz-lc4-d64m | 64 | 324 | 4530256 | 3.6 | 9.0 | 0.4 | 1.5 |
| caddy.tar | zstd-19 | 64 | 324 | 4601955 | 3.7 | 9.0 | 0.4 | 1.5 |
| caddy.tar | aerc-10 | 256 | 81 | 3472469 | 10.6 | 32.9 | 0.8 | 3.0 |
| caddy.tar | aerc-9 | 256 | 305 | 4463567 | 5.3 | 15.0 | 0.5 | 1.9 |
| caddy.tar | xz-lc4-d64m | 256 | 81 | 3984844 | 12.2 | 32.9 | 0.9 | 3.0 |
| caddy.tar | zstd-19 | 256 | 81 | 4079595 | 12.5 | 32.9 | 1.0 | 3.0 |
| caddy.tar | aerc-10 | 1024 | 21 | 3062153 | 36.9 | 129.1 | 2.4 | 8.9 |
| caddy.tar | aerc-9 | 1024 | 312 | 4487724 | 5.1 | 14.6 | 0.5 | 1.8 |
| caddy.tar | xz-lc4-d64m | 1024 | 21 | 3630764 | 43.7 | 129.1 | 2.9 | 8.9 |
| caddy.tar | zstd-19 | 1024 | 21 | 3724658 | 44.8 | 129.1 | 3.0 | 8.9 |
| caddy.tar | aerc-10 | 4096 | 6 | 2795503 | 133.7 | 508.5 | 8.5 | 32.8 |
| caddy.tar | aerc-9 | 4096 | 306 | 4481218 | 5.2 | 14.9 | 0.5 | 1.8 |
| caddy.tar | xz-lc4-d64m | 4096 | 6 | 3354232 | 160.5 | 508.5 | 10.2 | 32.8 |
| caddy.tar | zstd-19 | 4096 | 6 | 3444517 | 164.8 | 508.5 | 10.4 | 32.8 |
| hermes.jsonl | aerc-10 | 64 | 157 | 1716197 | 2.8 | 9.0 | 0.3 | 1.5 |
| hermes.jsonl | aerc-9 | 64 | 262 | 2052299 | 2.6 | 7.2 | 0.4 | 1.4 |
| hermes.jsonl | xz-lc4-d64m | 64 | 157 | 1929532 | 3.2 | 9.0 | 0.4 | 1.5 |
| hermes.jsonl | zstd-19 | 64 | 157 | 2014952 | 3.3 | 9.0 | 0.4 | 1.5 |
| hermes.jsonl | aerc-10 | 256 | 40 | 1264979 | 7.9 | 33.1 | 0.6 | 3.0 |
| hermes.jsonl | aerc-9 | 256 | 215 | 1902691 | 3.4 | 11.1 | 0.4 | 1.6 |
| hermes.jsonl | xz-lc4-d64m | 256 | 40 | 1494048 | 9.4 | 33.1 | 0.7 | 3.0 |
| hermes.jsonl | zstd-19 | 256 | 40 | 1583826 | 9.9 | 33.1 | 0.8 | 3.0 |
| hermes.jsonl | aerc-10 | 1024 | 10 | 852294 | 20.9 | 126.6 | 1.4 | 8.7 |
| hermes.jsonl | aerc-9 | 1024 | 219 | 1916824 | 3.4 | 11.2 | 0.4 | 1.6 |
| hermes.jsonl | xz-lc4-d64m | 1024 | 10 | 1048624 | 25.7 | 126.6 | 1.7 | 8.7 |
| hermes.jsonl | zstd-19 | 1024 | 10 | 1118628 | 27.4 | 126.6 | 1.8 | 8.7 |
| hermes.jsonl | aerc-10 | 4096 | 3 | 610083 | 53.2 | 461.2 | 3.4 | 29.8 |
| hermes.jsonl | aerc-9 | 4096 | 213 | 1908034 | 3.5 | 11.5 | 0.4 | 1.6 |
| hermes.jsonl | xz-lc4-d64m | 4096 | 3 | 797688 | 70.0 | 461.2 | 4.4 | 29.8 |
| hermes.jsonl | zstd-19 | 4096 | 3 | 848247 | 74.4 | 461.2 | 4.7 | 29.8 |
| hpc.log | aerc-10 | 64 | 123 | 214598 | 0.5 | 9.0 | 0.1 | 1.5 |
| hpc.log | aerc-9 | 64 | 141 | 419684 | 0.8 | 8.5 | 0.1 | 1.5 |
| hpc.log | xz-lc4-d64m | 64 | 123 | 374980 | 0.8 | 9.0 | 0.1 | 1.5 |
| hpc.log | zstd-19 | 64 | 123 | 415046 | 0.9 | 9.0 | 0.1 | 1.5 |
| hpc.log | aerc-10 | 256 | 31 | 181469 | 1.5 | 32.6 | 0.1 | 3.0 |
| hpc.log | aerc-9 | 256 | 85 | 404211 | 2.2 | 23.2 | 0.2 | 2.4 |
| hpc.log | xz-lc4-d64m | 256 | 31 | 340580 | 2.7 | 32.6 | 0.2 | 3.0 |
| hpc.log | zstd-19 | 256 | 31 | 399171 | 3.2 | 32.6 | 0.2 | 3.0 |
| hpc.log | aerc-10 | 1024 | 8 | 168926 | 5.3 | 125.5 | 0.3 | 8.8 |
| hpc.log | aerc-9 | 1024 | 87 | 403734 | 2.4 | 25.1 | 0.2 | 2.5 |
| hpc.log | xz-lc4-d64m | 1024 | 8 | 330084 | 10.3 | 125.5 | 0.7 | 8.8 |
| hpc.log | zstd-19 | 1024 | 8 | 395103 | 12.3 | 125.5 | 0.8 | 8.8 |
| hpc.log | aerc-10 | 4096 | 2 | 163059 | 20.1 | 488.1 | 1.3 | 31.3 |
| hpc.log | aerc-9 | 4096 | 84 | 403055 | 2.4 | 25.1 | 0.2 | 2.5 |
| hpc.log | xz-lc4-d64m | 4096 | 2 | 326468 | 40.2 | 488.1 | 2.5 | 31.3 |
| hpc.log | zstd-19 | 4096 | 2 | 393790 | 48.4 | 488.1 | 3.1 | 31.3 |

- Decoded amplification depends on block size, not codec: about 9x at 64 KiB and 500x at 4 MiB for 4 KiB reads. Density only lowers bytes read.
- Level 9 splits blocks by content, so above 64 KiB its groups stay small (5x read, 15x decoded on caddy) whatever B is; it pays with a larger file.
- Level 10 at 64 KiB groups is smaller than xz and zstd at the same size on all three files, but every decoded byte costs mixer time: the same
  amplification is roughly 33–125x more decode CPU than for the others (E-core val totals).
- Small groups cost density: level 10 on hermes grows from 610,083 at 4 MiB to 1,716,197 at 64 KiB (2.8x).

**Not tested:** real networks, disks or cold caches; seek with an actual index; files other than these three for first byte and access.
