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
