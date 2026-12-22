# Structure and history: results (worker G)

2026-12-22, Apple M2 Pro, clang -O3, one thread. Sizes are complete files, decoded and compared byte for byte (`rt.sh`).
Ideas and options were chosen on train and frozen before val; the holdout was not opened. Raw data: `results/`.
References (`base.sh`): `zstd -22 --ultra --long=27`, `xz --lzma2=preset=9e,dict=128MiB`.

## Findings

1. In snapshots of close releases the first copy holds 84-99% of the bytes. Model quality on new text matters more than deltas.
2. Removing matches of 512 bytes or more before the mixer was free on express, the one file checked. Removing shorter ones cost up to 15%.
3. In logs, comparing digits with the previous same-template record is the best single context: -9% on val, about 30 ns/byte.
4. Realigning the match after an edit saves 0.4% on val sources over the fairest control and 1.8% over a plain match. The idea has prior art.
5. **The testbed misses the decode budget.** It needs about 1.0-1.4 us per mixed byte. 100 MiB in 10 s allows 95 ns per input byte.

## 1. Snapshots (section 0.5 experiment)

`twostage.c`: 32-byte rolling-hash anchors sampled by content, extended both ways, sources always earlier in the output.
Gaps become literals, matches or ALIGN runs (hit/miss flag per byte against a fixed older diagonal, missed byte coded).
One stream, one reset, first snapshot included. Memory: 16 MiB anchor table; input and match chains are held whole.

| file (split) | separate xz | zstd | xz | no anchors | 512 anchors | + ALIGN | first copy, no anchors |
|---|---:|---:|---:|---:|---:|---:|---:|
| express (train) | 544752 | 139090 | 134372 | 142578 | 140235 | 140287 | 119133 |
| click (train) | 1965220 | 453964 | 444676 | 462943 | 459064 | 459004 | 393086 |
| fmt (train) | 2156832 | 595364 | 578672 | 605055 | 600785 | 600775 | 548377 |
| fzf (train) | 1932184 | 434573 | 419672 | 435025 | 430339 | 430369 | 385123 |
| caddy (val) | 3304668 | 912259 | 889116 | 930326 | 920614 | 920798 | 820720 |
| clap (val) | 1426072 | 496240 | 486004 | 508744 | 504274 | 504441 | 495462 |
| hono (val) | 6285144 | 1599751 | 1588456 | 1623249 | 1613326 | 1612708 | 1599936 |

- The prototype loses to xz on every tar. Its parser and literal model are weaker, so only the ablation columns judge the ideas.
- ALIGN is worth at most 0.04% on real snapshots: **rejected**.
- 48-byte anchors are worse than 512 on all four train tars (express 146108 against 140287).

Hostile files: click 8.4.0 plus an edited copy. ALIGN and no-ALIGN columns use 48-byte anchors.

| edits | xz | no anchors | anchors | + ALIGN |
|---|---:|---:|---:|---:|
| random, 1 per 1000 bytes | 384760 | 398933 | 401594 | 401587 |
| 1 per 100 | 417164 | 443649 | 447561 | 446921 |
| 1 per 32 | 486444 | 538479 | 537416 | 533245 |
| 1 per 12 | 654620 | 740960 | 741287 | 733660 |
| substitutions only, 1 per 32 | 453548 | 479549 | 489035 | 489955 |
| 60 identifiers renamed, blocks moved | 445924 | 470879 | 468162 | 468145 |

## 2. Where the bytes are in logs and JSONL

Testbed `cm.c`: orders 1-4 and 6, two word contexts, match model, two-layer mixer, two APMs.
Bytes per token class with all contexts on (`-m 6 -x 255`, no dedupe; `results/cls.txt`):

| class | openstack | ci-ripgrep | linux | ghe-a | swesmith-a |
|---|---:|---:|---:|---:|---:|
| timestamp | 36518 | 58483 | 17200 | 1128 | 1234 |
| number | 173220 | 5260 | 19506 | 9917 | 15437 |
| hex id | 8956 | 13677 | 1218 | 23278 | 920 |
| path | 5051 | 22403 | 1751 | 27732 | 3094 |
| word | 90501 | 29858 | 12869 | 31989 | 63557 |
| JSON key | 0 | 0 | 0 | 3266 | 26 |
| punctuation | 3274 | 5041 | 1692 | 12314 | 23159 |
| whitespace, newline | 2245 | 4787 | 1458 | 2770 | 6059 |

- openstack holds 13117 distinct UUIDs. If they are random, that is about 200 KB, or 62% of its best size, and cannot be removed.
  They appear under "number" and "word", because the classifier splits tokens such as `req-<uuid>` by character.
- ghe-a holds 1241 distinct SHA-1 values, about 25 KB of 113 KB, also incompressible.
- CI logs: 42% of the bytes are timestamps, mostly sub-second digits.

Contexts on five train files (linux, ci-fd, ghe-a, swesmith-a, gin; `-m 0`, no dedupe), total 469557 with none and 429303 with all:

| context | added alone | cost of removing it from the full set |
|---|---:|---:|
| numeric delta to the previous same-template record (8) | -5.5% | +1.20% |
| column and byte above (2) | -4.3% | +0.72% |
| digit-collapsed line template (4) | -2.3% | +0.24% |
| digit lane (64) | -1.7% | +0.37% |
| field ordinal (1) | -1.2% | +0.30% |
| JSON key (128) | -1.0% | +0.55% |
| path/token prefix (16) | -0.4% | +0.25% |
| indentation (32) | -0.3% | +0.05% |

Largest single gains from numeric delta: linux.log 78240 -> 58822 (-25%), val hpc.log 257742 -> 181352 (-30%).
These were tested as mixer contexts only. Column-splitting transforms were not built.

Val, 9 logs and JSONL files, `-A 512` (xz 1978976, zstd 2188765):

| options | bytes | against first row |
|---|---:|---:|
| `-m 0` | 1523658 | |
| `-m 0 -x 8` | 1385289 | -9.1% |
| `-m 0 -x 10` | 1358622 | -10.8% |
| `-m 6 -x 10` | 1300823 | -14.6% |
| `-m 6 -x 255` | 1271398 | -16.6% |

## 3. Proposal: edit-aware match model

**Hypothesis.** After an edit the right prediction is still in the old version, a few bytes away. Finding it before the 5-byte
hash can should save bytes on edited copies with no side information. It is refuted if it does not beat a match model that
keeps its diagonal and has the same extra context (`-m 5`).

**Derivation.** Let o be the old window (96 bytes back, 160 ahead of the break) and c the new byte. S[k] scores the alignment of
the last new byte with o[k]: S'[k] = S[k-1] + 1 if o[k] = c, otherwise S[k-1] / 4. This is a gap-free local alignment row. An
insertion or deletion only moves the best k. The predicted byte is o[k*+1], with ties going to the nearest diagonal. The row
runs only after a break and stops at score 16 or after 600 bytes. The learned confidence depends on the score, so a bad
alignment costs little. The decoder repeats the same steps, so nothing is transmitted.

**Ablation** (`-A 512`): m0 drops on mismatch, m1 keeps the diagonal, m5 = m1 + aligned old byte as context,
m2 realigns, m6 = m2 + the same context.

| file | m0 | m1 | m5 | m2 | m6 | m6 vs m5 |
|---|---:|---:|---:|---:|---:|---:|
| express | 107826 | 106410 | 105162 | 104669 | 103808 | -1.29% |
| click | 377856 | 375217 | 372968 | 369249 | 367262 | -1.53% |
| fmt | 465764 | 461770 | 458495 | 455515 | 453693 | -1.05% |
| fzf | 338447 | 334910 | 332373 | 332871 | 331732 | -0.19% |
| requests.log | 653325 | 638770 | 631005 | 633161 | 628310 | -0.43% |
| edits 1 per 32 | 536149 | 508932 | 502567 | 440515 | 438260 | -12.8% |
| substitutions only | 549949 | 412623 | 410821 | 415445 | 414411 | **+0.87%** |

| val | xz | m0 | m1 | m5 | m6 | m6 vs m5 | m6 `-x 255` |
|---|---:|---:|---:|---:|---:|---:|---:|
| caddy | 889116 | 727899 | 722234 | 715845 | 709845 | -0.84% | 680974 |
| clap | 486004 | 398509 | 394949 | 390626 | 386458 | -1.07% | 368559 |
| hono | 1588456 | 1489525 | 1484423 | 1477158 | 1474338 | -0.19% | 1451007 |
| zlib | 1323160 | 1235600 | 1227542 | 1221671 | 1224719 | **+0.25%** | 1197103 |
| leveldb | 173076 | 136193 | 135152 | 134298 | 134254 | -0.03% | 129073 |
| libuv.log | 510648 | 401247 | 393706 | 389522 | 384112 | -1.39% | 359981 |
| tornado.patch | 244376 | 197952 | 194777 | 193115 | 191294 | -0.94% | 179583 |
| total | 5214836 | 4586925 | 4552783 | 4522235 | 4505020 | **-0.38%** | 4366280 |

The hypothesis holds on 6 of 7 val files, but the gain is small. It fails on zlib, and on substitution-only edits, where keeping
the diagonal is already right. Realignment was not compared with `-m 5` on logs, so the log gain of `-m 6` is not all its own.
Line-start guesses after a newline (`-m 3`) change under 0.02% on the five real train files: **rejected**.

**Prior art, so no novelty claim.** Searched the web on 2026-12-22 (excerpts, READMEs and changelogs, not full source).
- [dnac](https://github.com/timotheos-chatzichristidis/dnac): after a miss, searches +-12 positions for 3 agreeing bases and
  mixes the shifted match as an extra input. This is the same idea for DNA.
- [Allison, Edgoose, Dix 1998](https://allisons.org/ll/Publications/1998ISMB/): sums over all alignments, including indels.
- [paq8px v181](https://github.com/hxim/paq8px/blob/master/CHANGELOG): recovers a match after a 1-byte mismatch (close to m1).
- [Substitution-tolerant models, GeCo](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC7657843/): substitutions only.

What differs here is the byte alphabet, the wider asymmetric window and the run-length row. That is an engineering variant.

## 4. Dedupe length before the mixer (`-m 0`)

| | none | 512 | 128 | 32 |
|---|---:|---:|---:|---:|
| express bytes | 107827 | 107826 | 113139 | 123730 |
| express bytes mixed | 4648960 | 1365840 | 761570 | 462222 |
| click bytes | not run | 377856 | 381987 | 394335 |
| click bytes mixed | 8448000 | 2143249 | 1792306 | 1328706 |

## 5. Cost

Minimum encoder CPU of 5 runs on express with `-A 512` (1365840 mixed bytes, load average 13, so treat as approximate):

| options | s | extra ns per mixed byte |
|---|---:|---:|
| `-m 0` | 1.39 | |
| `-m 0 -x 8` / `-x 2` / `-x 10` / `-x 255` | 1.43 / 1.43 / 1.65 / 1.97 | 29 / 29 / 190 / 425 |
| `-m 1` / `-m 5` / `-m 2` / `-m 6` | 1.47 / 1.54 / 1.62 / 1.65 | 59 / 110 / 168 / 190 |

`-x 10` costing more than its two parts is probably noise. Decoder peak RSS: 141 MiB (`-m 0`), 285 MiB (`-m 6 -x 255`), over the
256 MiB limit. Each context table is 16 MiB (`-M 19`).

## 6. Recommendations for worker F, by bytes saved per ns

1. Remove matches of 512 bytes or more first. Sweep 256-2048 in your own mixer: only 32, 128 and 512 were tried here.
2. Add the numeric-delta context (`line_update`, `-x 8`): -9.1% on val logs for about 30 ns.
3. Add column + byte above (`-x 2`): a further -1.9% on val logs for about 30 ns.
4. Keep the match pointer after a mismatch and use the aligned old byte as a context (`-m 5`): -1.4% on val sources, about 110 ns.
5. JSON key (`-x 128`) if JSONL matters: ghe-b 471295 -> 459192 (-2.6%).
6. Realignment (`-m 6`) last: a further -0.38% on val sources for about 80 ns. Gate it to run only after a break.
7. Skip indentation, line-start guesses and aligned residuals.

## 7. Reproduce

    cd research/structure/proto; S=/Users/bene/Compressed_AER/scratch/g; V=/Users/bene/Compressed_AER/scratch/b/corpus/val
    clang -std=c17 -Wall -Wextra -O3 cm.c -o $S/cm
    clang -std=c17 -Wall -Wextra -O3 twostage.c -o $S/twostage2
    clang -std=c17 -Wall -Wextra -O2 tool.c -o $S/tool
    sh cmrun.sh $S/cm $S/t "-A 512 -m 6 -x 255" $V/caddy.tar        # csv row; prints a FAIL line on any mismatch
    sh ts512.sh $S/twostage2 $S/t $V/caddy.tar $S/pv/caddy.v0
    $S/tool mutate $S/parts/click.v0 $S/h/click-r32 32 3             # hostile input
    sh ../base.sh $S/tmp $V/caddy.tar

## 8. Limits

- Sanitizers (ASan, UBSan) ran on small files only: empty, 1 byte, a source file, ci-fd.log (cm) and /bin/ls (twostage).
- Corrupt archives were not fuzzed. The prototypes hold the whole input in memory and are not meant for the product.
- `cm` builds its tables with `exp()`, so its archives are only safe on the same libm. A product version needs integer tables.
- Val has three snapshot projects and one git log, too few for a general claim about snapshots.
