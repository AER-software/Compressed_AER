# RC2 candidate: audit of step 1

Tag `rc2-candidate` (9cec71b), clean clone, Apple clang 21, 10 cores (6+4), 16 GiB, 2026-12-24, 1-minute load 25-47.

**Verdict: step 1 fails. One defect of the codec (D1).** Under the rules of bench/RC2_FREEZE.md the holdout would have stayed closed for this reason alone.
On the lead's instruction only step 1 was done. `SEALED_HOLDOUT2` was not opened; nothing was run on it and it is still mode 000.

## Defects

**D1 (serious): a level 12 file made with default settings can be refused by `aerc unpack` with default settings.**
The frame is valid and no data is lost, but the default command answers MEMORY_LIMIT, and whether it does depends on the number of processors.

| input | blocks | fails with | decodes with |
|---|---|---|---|
| mozilla + dickens + xml, 66,758,206 bytes | 48 LZA, then 1 BWT | default (10 threads), `-T 7`, 8, 10 | `-T 1`, 3, 4, 5, 6 |
| first 25,000,000 bytes of mozilla + dickens + xml + x-ray, 49,011,966 bytes | 16 LZA, then 2 BWT | default, `-T 6`, 7, 8, 10 | `-T 1`, 3, 4, 5 |
| dickens + xml + mozilla, 66,758,206 bytes | 1 BWT, then 48 LZA | none | all tried |
| generated mixed data, 64 MiB and 64 MiB +-1 | | `-T 10` | `-T 1`, 3 |

    cat mozilla dickens xml > a; aerc pack -L 12 -o a.aer a    # exit 0, "verified"
    aerc test a.aer                                            # exit 1, MEMORY_LIMIT
    aerc unpack -M 400000000 a.aer | cmp - a                   # equal

* Cause: `dec_batch` (src/aer.c) gives the LZA decoder as many threads as fit into the memory left at that moment and keeps them until the end. A later BWT block of 16 MiB
  then lacks room even for one thread. Checked: a scratch copy that frees the LZA decoder when a BWT block is short of room decodes the first two inputs with 7 and 10 threads. That is a proof of cause, not a reviewed fix.
* `pack -o` does not notice, because `verify` in src/cli.c decodes without a memory limit. It reports success for a file that the next command refuses.
* The test suites do not notice, because their level 12 inputs are at most 3.5 MB; the benchmark sets do not, presumably because none of their files is large and mixed in this order (not checked file by file).
* Consequence for the criteria: C6 (every output reconstructs) does not hold for the default command line on such files. C7 (256 MiB) holds only because the decoder refuses.

## Weaknesses

**W1: the differential fuzzer never sees a BWT block.** All level 12 seeds of `tests/conformance/fuzz_diff.sh` turn into LZA blocks (`aerc list`), so its "0 with rows only the reference checks" says nothing about block type 5.
The strong BWT form, new in level 10, is not among its seeds either. My own runs below cover both and found no disagreement.

**W2: `-b` and `-r` are silently ignored at level 12** (byte-identical output). include/aer.h does not say so. A user who asks for resets gets none.

**W3: memory for packing.** Level 12 with 10 threads used 818 MiB RSS on the 66.8 MB file. For a 5 MB file the allocator peak was 629 MiB, against 149 MiB with one thread.

**W4, by design:** without a checksum, the library delivers wrong content for some damaged BWT blocks that the reference refuses (61 of my cases). FORMAT.md section 9 allows this. `aerc` always writes the checksum.

## What passed

| check | result |
|---|---|
| build | no warnings; binary identical to the lead's (sha256 476823816e96...) |
| `make test` | exit 0 |
| `make test-reference` | exit 0; 2,084 checks; 4,000 damaged frames |
| `make test-math` | exit 0 |
| `make test` and `make test-reference` under ASan + UBSan | exit 0 both, no report |
| same bytes for `-T` 1, 3, 10; decoding with 1, 3, 10; reference decoder | sizes 0, 1, 4095, 4096, 1 MiB and +-1 (random, repetitive, zero, mixed), levels 10 and 12: 56 of 56. 16 MiB and +-1 (random, repetitive, mixed): level 12 9 of 9, level 10 9 of 9. 64 MiB and +-1: level 12 6 of 9, **the three mixed ones fail by D1**, and only there; the frames are the same for all thread counts and the reference decodes them. Level 10: 4 of 4 tried (mixed at -1 and +1, repetitive at 0, random at +1) |
| damaged frames, own fuzzer | 25,266 cases, 0 wrong. See below |
| `-M` from 256 MiB down to 1 MB, `-m` exact and one less, trailing byte | clean refusal, no output, RSS below the limit |
| allocator peak against `max_memory` and `aer_encoder_memory` | never above; no leak |
| allocation failures, every one in the decoder and a sample in the encoder, 58 cases, ASan | all NOMEM, no leak |
| hostile input for the sorter, 8 MiB (Fibonacci, Thue-Morse, long periods, one odd byte) | at most 0.55 s of CPU; round trip exact |
| frames of many tiny blocks, each paying the full set-up | about 14 MiB per CPU second at worst among those tried (BWT blocks of 4 and 64 KiB, LZA blocks of 64 and 256 bytes; not smaller ones) |
| level 10 frame of mozilla (22 CM, 27 LZA) with 1 and 10 threads | exact. The same for mozilla + ooffice + sao, 64.6 MB (25 CM, 37 LZA) |

Own fuzzer: bit flips, overwritten, deleted and inserted bytes, truncation; decoded with 1, 3 or 10 threads, in one call and in random pieces, partly with little memory. With the checksum: refused, or the exact content.
Without it: the same answer as `reference/aer_ref`. Every proper prefix gives TRUNCATED. Block types LZ, CM, LZA, fast BWT and strong BWT. 8,493 of the cases ran against a library built with ASan and UBSan.
Level 10 frames got only 193 cases in my own runs, because each decode sets up large tables; the CM code gets most of its fuzzing from the project's own suite.

## Not checked

Steps 2 to 7: no sizes, times or memory for C1 to C5 and C8, so no verdict on them. No thread sanitizer (the lead runs one), no gcc, x86 or scalar cross-check beyond `make test`.
D1 was mapped on a machine with 10 processors only; the thread count at which it starts depends on the file.

## Before the next candidate

1. Fix D1, and let `pack -o` verify with the limits that `unpack` uses.
2. Add a test with LZA blocks followed by a full BWT block in a 64 MiB window, decoded with many threads at the default limit. Nothing smaller shows it.
3. Put fast and strong BWT frames into the seeds of fuzz_diff.
4. Document `-b` and `-r` at level 12, or refuse them.
5. Benchmark level 10 with default threads at least once: the codec line decodes it with `-T 1`, which would hide a defect of this kind.

Harness and logs: /Users/bene/Compressed_AER/scratch/audit2/own (mutate.c, api.c, case.sh, gen.py, craft.c, strong.c) and ../log.
