# RC2 notes

## R01: the target (2026-12-24, general, 24 files, 314,749,364 bytes, 5 alternating runs, load 11-14)

| codec | bytes | encode wall, MB/s | encode per CPU s | decode wall, MB/s | decode per CPU s |
|---|--:|--:|--:|--:|--:|
| Apple gzip 479 -6 | 105,500,650 | 26-29 | 31-34 | 380-547, median 522 | 552-616 |
| libdeflate 1.24 -6 | 104,822,139 | 73-87 | 88-96 | 388-597, median 544 | 545-677 |

## R02: inverse BWT

Two bytes per step, 16 interleaved chains per thread, 512 stored start rows. Median of 7, load 11-19. Table building and entropy decoding are not included.

| data | 1 thread | 4 | 6 | 8 | 10 |
|---|--:|--:|--:|--:|--:|
| dickens, 10 MB | 203 | 505 | 755 | 715 | 595 |
| enwik8, 16 MiB | 115 | 423 | 521 | 470 | 491 |
| mozilla, 16 MiB | 234 | 552 | 630 | 571 | 578 |
| enwik8, 48 MiB | 184 | 332 | 391 | 374 | 218 |

**Strict reading: out of reach for this method.** One core inverts at about 200 MB/s where gzip decodes at 550.
