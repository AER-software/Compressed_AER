# Decision memo, 2026-12-24

**Engineering: INCOMPLETE, see STATUS.md for the one requirement that was not met. Benchmark: TARGET MET on developer data** (verdict of the independent auditor, audit/FINAL.md). Artifact: tag `rc1`, format contract C-0.9.

## Result

Sealed holdout, opened once, 17 files from 17 projects, 144,958,380 bytes. Primary candidate and baseline were fixed before (bench/PROTOCOL.md).

| | bytes | against the baseline | encode MiB/s | decode MiB/s | RAM encode / decode |
|---|--:|--:|--:|--:|--:|
| **aerc level 10** | **7,702,945** | **-23.6%** [-34.4, -16.8] | 2.7 | 9.5 | 335 / 124 MiB |
| best qualifying rival: xz 9e, lc=4, 64 MiB, nice=273 | 10,084,464 | | 1.7 | about 200 | 261 / 23 MiB |
| near miss: kanzi LZP/TPAQ 32 MiB (over the RAM limit) | 8,748,571 | -13.2% | 5.9 | 7.8 | 275 / 275 MiB |
| aerc level 11 (over the CPU limit) | 7,129,132 | -29.3% | 1.7 | 5.2 | 228 / 130 MiB |

Speeds are per CPU second, one core. As one concatenated file: 8,070,821 against 9,957,020 bytes (-18.9%). Every file is smaller than with xz; the smallest gain is 6.4%.
Plots: bench/plots/.

## Champion per resource class

| class | choice |
|---|---|
| Archive (10 s decode per 100 MiB, 256 MiB), developer data | aerc level 10 |
| Archive, small messages of 1 KiB to 1 MiB | aerc level 10 (small-val, -13.4% against tuned xz). Up to 4 KiB brotli 11 is smaller: 20,895 against 21,915 bytes |
| **Archive, general files** | **kanzi level 7**. Level 10 is 2.9% smaller but takes 257% of the decode limit, so it does not qualify |
| Archive that is restored often, or over a link faster than about 1.2 Mbit/s | xz, brotli 11 or zstd 19; level 10 decodes about 20 times slower than xz |
| No CPU limit | aerc level 11 on this data; paq8px is smaller on dev-smoke (635,911 against 741,558 bytes), at about 100 s of CPU per MiB |
| Pure LZ, fast decode | not aerc: level 9 is 5.0% larger than the tuned xz on the holdout |
| Live streams | aerc level 1 meets its own targets (160 MiB/s in, 685 out, 4 MiB RAM). Where CPU counts more than size: zstd -1, 7.5% larger at under a third of the encode CPU, or lz4 (research/accounting/README.md) |

## Most important weaknesses

0. **General files are out of reach.** Data without long repeats sends nearly every byte through the mixer: 92.6 s of decode CPU where 36.0 s are allowed (research/accounting/README.md).
1. **Decode CPU depends on load.** The seven deciding timings used 80% (files) and 87% (concatenated) of the limit, all below 100%. The single size run on the busier machine used 115% and
   104%. The concatenated training set is over the limit on a busy machine. A later run of 30 blocks on the validation data gave medians of 73% and 79%, with 3 of 60 sums over the limit (bench/PROTOCOL.md, addendum).
2. Encoding and decoding cost about the same; there is no cheap decoder for the dense levels.
3. Evidence comes from one Apple M2 Pro. x86-64 ran only through Rosetta: equal bytes, unknown speed.
4. The format is experimental and new. Keep originals.

## What made the difference

The whole gain comes from replacing LZ plus Huffman by a small mixer that predicts matches itself: one flag for a predicted byte, bitwise mixing for the rest, a planner that spends a fixed decode budget.
Next in value: the encoder's choice of what the mixer weights depend on, contexts for numbers and columns, two match lengths. Tried and dropped: rANS, explicit LZ tokens,
column and lane transforms, dedupe in front of the mixer, aligned residuals, wavelets, Rice codes, two bits per step. All entries are in experiments.csv and research/.
The spacecraft track gave one idea to the codec, structure as contexts instead of transforms (research/space/DECISION.md).

The codec's parts have prior art (lpaq, paq8, lpaq-style match models); no novelty is claimed.

## Most promising next experiment

An LZ block type for stretches where nearly every byte is mixed. It is legal in the current format, needs only encoder work, and is the only known lever for the hard
concatenated case, where the mixer already runs at its fastest setting. Second: more weight-set selectors, the source of the last 2%. Both need a new holdout.

## Reproduce

    git clone https://github.com/CindeaBenedict/Compressed_AER.git && cd Compressed_AER && git checkout rc1
    make release test test-reference

Then audit/README.md for the full evaluation. Corpora are rebuilt with bench/corpus_*.sh from pinned public sources; they are not in the repository.

## Open, needs the owner

- Building OpenZL and lzbench (downloads and runs third-party code; refused by the permission check). OpenZL is therefore unmeasured. Script: bench/refs_extra.sh.
- CCSDS test vectors need a login, so no conformance statement is possible.
- A licence for this repository.
