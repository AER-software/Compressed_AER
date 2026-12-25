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

## R08: why no symbol of the nibble coder can lose its share

A model holds cumulative counts c[0] = 0 .. c[16] = 32768. The update for a coded symbol s is c[i] += floor((t[i] - c[i]) / R), R = 2^rate, where the target t gives
every symbol the width 12 and s the rest. Claim: every width D = c[i+1] - c[i] stays >= 12.

For integers a, b: floor(a/R) - floor(b/R) >= (a - b - (R-1)) / R. With the target width T >= 12 the new width is

    D' >= D + (T - D - (R-1)) / R >= 12 + (D - 12)(R-1)/R - (R-1)/R = 12 + (D - 13)(R-1)/R

* D = 12: D' >= 12 - (R-1)/R > 11, and D' is an integer, so D' >= 12.
* D >= 13: D' >= 12 directly.

The ends stay: t[0] = 0 and c[16] is a constant. Initially all widths are 2048. The coder uses m[i] = floor((a[i] + b[i]) / 2); two widths together are at least 24, so a width of the
mean is at least 12. Hence no count is ever 0, no table repair is needed, and the most expensive symbol costs log2(32768/12) = 11.4 bits.

## R13-R16: the strong stage (level 10)

* The first decoder ran at 8-10 MB/s. Cache misses were suspected and ruled out: smaller tables gave nothing. The cause was a chain of about 85 cycles from one decision to the next
  estimate. Computing the estimates for both outcomes in advance and choosing afterwards gives 1.4 to 1.8 times the speed with the same bytes.
* Coding several lanes with one shared model costs 3-5% size on text: a lane does not see what the others have just learnt. Rejected.
* The two-byte tables shrank from 45 MB to 5 MB without loss.

## R17: suffix sorting

A bucket sort with a work budget gives up on repetitive input. Induced sorting has no such case and is twice as fast on one thread; it is now used unless one block has more than five threads.

## R18: size and decoding speed exclude each other in this design

| level 12, general | bytes | decode wall | decode CPU |
|---|--:|--:|--:|
| BWT where a sample says so, LZA elsewhere | 73,168,924 | 1.398 s | 5.24 s |
| LZA only | 85,239,679 | 0.625 s | 1.67 s |
| gzip -6 in the same sessions | 105,500,650 | 0.555 s | |

LZMA2 needs 73,780,732 bytes. The BWT choice saves 12 MB; without it C1 fails by 16%. With it the decoder needs 5.2 s of CPU. Six fast and four slow cores do the work of about eight fast ones,
so even perfect scaling gives 0.65 s, above the 0.555 s of gzip -6. That is a bound for this design on this machine, not for every design.

## R23: why C1 and C3 do not both hold for this decoder

**Out of date since R41 (2026-12-25).** With lasting decoder threads (R28) and the repaired parser (R35 to R39) the cheapest choice that passes C1 on general needs 0.51 to 0.52 s against 0.46 to 0.47 s of gzip -6: a miss by about 11%, at four times the encoding time of gzip -6.
R41 is level 12 with three lines of src/pack.c changed: `use[j] = 0` instead of the comparison of samples, and near, far, passes of 8, 32, 3. The text below describes candidate 3.

`research/rc2/frontier.c 73780732 research/rc2/sessions/s1.csv research/rc2/sessions/s2.csv` tries every choice of files that keep BWT blocks (medians of five runs).

* LZA only: 85,239,679 bytes in 0.625 s. gzip -6: 0.555 s.
* Any choice below LZMA2's 73,780,732 bytes adds at least 0.751 s. That alone is more than gzip's whole time, even if everything else were free.
  It is wall time as measured, with the cores used as they are (corrected after the audit, audit/RC2-candidate2.md): the CPU time behind it is 3.47 s, and 5.14 s with LZA. On eight
  fast-core equivalents used perfectly that is 0.64 s, 16% above gzip.
* With gzip's whole time for BWT blocks and everything else free, the smallest total is 76,122,719 bytes.

Limits of the argument: it is by file, not by region; the times are of this machine at load 10-16; it says nothing about block types not built here. Two outside facts point the same way: LZA with the parses
of level 9, which cost 464 s of CPU, still needs 75,622,928 bytes (R07); and of the rival settings with a full run on general, those below 73.8 MB need 3.7 to 74 s of decode CPU, gzip 0.5 s.

A pass would need an inverse BWT with its entropy stage several times faster, or an LZ format 13% denser at the speed of LZA with a parser within 28 s of CPU. Neither is known to me.

Can the cores be used better? Measured later at load 9 to 13 (not registered beforehand; medians of 7, output to /dev/null):

| threads | enwik8 | webster | nci |
|--:|--:|--:|--:|
| 1 | 2.386 s | 0.673 | 0.535 |
| 4 | 0.706 | 0.245 | 0.173 |
| 6 | 0.748 | 0.331 | 0.139 |
| 8 | 0.811 | 0.285 | 0.115 |
| 10 | 0.517 | 0.334 | 0.116 |
| best single run at any count | 0.500 | 0.220 | 0.112 |

From four threads on there is little gain. The work is mostly random reads in a table of 64 MB per block, so I take memory, not idle cores, to be the limit; that was not isolated by an experiment.
Without the savings of any one of these three files C1 fails. Their best runs add up to 0.83 s (0.74 s with a later run of enwik8 in 0.407 s at load 8); gzip -6 decodes all 24 files in 0.555 s. The figure of 0.64 s above is therefore optimistic for this machine.
