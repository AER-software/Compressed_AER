# RC2 acceptance protocol

Declared 2026-12-24, before any RC2 code or any measurement of Deflate-6. RC1 stays frozen at tag `rc1`. bench/PROTOCOL.md still applies where this file is silent.

## Criteria

One RC2 configuration (one command line, no per-file switches given by the user) is the **primary candidate**. Criteria C1 to C3 are judged on the same run of that same configuration.

| id | requirement |
|---|---|
| C1 size | total complete bytes smaller than LZMA2, on `general` and on the new sealed holdout. LZMA2 = the smaller total of `xz -9e` and `xz lc=4,pb=0,dict=128MiB,nice=273` |
| C2 encode | faster than Deflate-6: sum over files of the median wall time below that of `gzip -6` |
| C3 decode | the same for decompression |
| C4 developer data | at least 23.6% smaller than `xz-lc4-d64m` on the RC1 holdout (used, so only a regression check), and not larger than RC1 level 10 on val |
| C5 decode deficit | on `general`, decode CPU within 10 s per 100 MiB (RC1 level 10: 257%), without exceeding RC1's 67,361,665 bytes |
| C6 exactness | every output reconstructs exactly; independent decoder, malformed-input tests, sanitizers |
| C7 memory | peak RSS reported for every row; decode at most 256 MiB |
| C8 rivals | OpenZL and libaec built and measured on data they are made for, next to xz, zstd, brotli, bzip3, bsc, kanzi, 7z PPMd |

**Two readings of "faster" are always reported, and neither replaces the other.**

* **Wall:** RC2 may use every core. `gzip -6` has one thread, because Deflate as shipped has no more. A pass here is a statement about waiting time only.
* **Strict:** both on one core, CPU seconds. Also against `libdeflate -6`, the fastest known Deflate-6, and a parallel Deflate (independent chunks, as many threads as RC2).

A pass in wall time and a fail in the strict reading is reported as exactly that, in the same sentence. C1 to C3 are "met simultaneously" only if one configuration passes all three.
Whether C4 holds for that same configuration or only for another level is stated too.

## Data

* `train`, `val`, `small-*`: as before, for development. The RC1 holdout is used up and serves as a regression set only, after the freeze.
* `general` (Silesia, Canterbury, enwik8) was descriptive for RC1. **For RC2 it is development data**: parameters may be chosen on it, so results on it are not evidence of generalisation.
* `holdout2`: new, heterogeneous, sealed. Sources are listed and hashed before the freeze; no compressor touches it until an independent auditor opens it once, for one frozen candidate.

## Experiments

Each experiment gets a row in research/rc2/ledger.csv with hypothesis, predicted number and go/no-go rule, **committed before it is run**. The result is added in a later commit. Git order is the proof.
An experiment run without a prior commit is marked `unregistered` and may not support a decision alone.

## Timing

Wall times are medians of at least 5 alternating runs, with the 1-minute load recorded. This is a shared laptop: a comparison counts only if both codecs were run in the same alternating session.
A margin below 10% is reported as "not separable".
