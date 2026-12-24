# RC2, fourth candidate: audit stopped in step 1

Tag `rc2-candidate4` (5273390), clean clone in scratch/audit4/repo, Apple clang, M2 Pro, 10 cores, 16 GiB, night of 2026-12-24 to 25. I did not write the codec.
Plan: bench/RC2_FREEZE.md. Logs: scratch/audit4/raw. My test programs: scratch/audit4/own.

**Stopped before unsealing. SEALED_HOLDOUT3 was not opened, listed or hashed, and its mode was not changed.** Level 10 can write a frame that does not give back its input (D1).
The developer confirmed D1 while I was still testing and withdrew the candidate. I finished step 1 to look for more.

## Verdicts

| | Verdict | Why |
|---|---|---|
| C1 size | not measured | step 3 not reached |
| C2 encode, wall and strict | not measured | step 4 not reached |
| C3 decode, wall and strict | not measured | step 4 not reached |
| C4 developer data | not measured | step 5 not reached |
| C5 decode CPU of level 10 | not measured | step 5 not reached |
| C6 exactness | **missed** | D1: wrong content. D2: a valid frame refused by the default command |
| C7 peak memory of encoder and decoder | not measured as a criterion | only the single readings under "Memory" |
| C8 rivals | not measured | step 3 not reached |

## Defects

| | Severity | What | In candidate 3 too |
|---|---|---|---|
| D1 | **stops the release** | level 10 above 64 MiB: wrong content after the first 64 MiB | yes |
| D2 | **high** | level 10 from a pipe: `aerc unpack` can refuse the frame with MEMORY_LIMIT | yes |
| D3 | medium | the new index takes quadratic time on chosen content | no, new |
| D4 | low | `make sanitize` fails, so the tests after it never run | not checked |
| D5 | theoretical | the ring's 32-bit counters collide after 2^32 blocks in one frame | not checked |

### D1: the first byte of a second chunk

* `enc_pack` (src/aer.c) codes content in chunks of 64 MiB (PACK_MAX). Only the first chunk gets RESET. With `sub` = 1 a literal is stored as the difference to the byte D back.
* `emit` (src/lza/parse.c) counts positions from the start of the *chunk*, so for the first byte it takes the earlier byte as 0. FORMAT.md and the decoder count a byte as 0 only before `lo`, and without RESET that byte is visible. The decoder therefore adds the last byte of the chunk before.
* `tally` and `lit_price` have the same condition, which only affects prices.
* It happens if the first block of a later chunk is an LZA block with `sub` = 1 and the byte before it is not 0. Later differences and matches carry the error on.
* Reproduction (`own/chunk.c`; it calls `aer_pack` twice as `enc_pack` does and decodes with the public API, checksum left out): 300,000 of 300,000 bytes after the border are wrong, the first at offset 67,108,864. Status is OK because that frame has no checksum. With one, as `aerc` writes, the error is reported as CHECKSUM, but the content is lost all the same.
* `own/chunkk.c`, random walks with nine step sizes: 6 of 9 wrong with candidate 4, 5 of 9 with candidate 3. **The defect is older than this candidate, and the audit of candidate 3 missed it.**
* Level 12 is not affected: it calls `aer_pack` once per chunk, each with RESET.
* I have not hit it through the unforced command line; see "End to end" below. `aerc pack -o` decodes once and would fail instead of publishing the file. `aerc pack` to standard output and `aer_encode` report success.

### D2: level 10 from a pipe writes frames that the default `unpack` refuses

    own/markov 67108864 5; own/gen 1048576 29 77; own/markov 2000000 5   (70,157,440 bytes, concatenated as em29)
    aerc pack -L 10 < em29 > em29.aer      # exit 0, no warning
    aerc test em29.aer                     # exit 1, MEMORY_LIMIT; also with -T 1
    aerc test -T 1 -M 290000000 em29.aer   # exit 0

* Without a known size the window is 2^27, and the decoder holds 160 MiB of history. A full strong BWT block needs about 82 MiB of work space plus its payload (here 12,281,124 bytes in the first block). Together that is above 256 MiB.
* The table size of CM blocks is limited so that the decoder stays below that (`DEC_HEAP`). Nothing does the same for BWT blocks at level 10.
* README promises 256 MiB of RAM to decode for level 10. The data is intact and decodes with `-M`, but nothing tells the user, since only `pack -o` verifies.

* It does not need a large input. 17,000,000 bytes (`own/markov 17000000 5`) from a pipe are refused with candidate 4 **and with candidate 3**. The same bytes given as a named file pass, because then the size is known.
  The piped frame decodes to the right content with `-M 270000000`, just above the default of 268,435,456 (raw/stdin-limit.log).
* Three of the nine contents made for the search for D1 ran into this as well (raw/e2e-chunk.log).

### D3: quadratic time in aer_prefix_sort

* `sort_items` takes the median of three fixed positions as its pivot. For the index the work budget is INT64_MAX, so nothing stops a bad case. The budget would not see this one anyway: it counts calls of `deeper`, not partition passes.
* `own/killer.c` writes 10-byte records on which each pass removes two records. CPU time of the sort alone, one thread (raw/killer.log):

| bytes | chosen order | same records shuffled |
|--:|--:|--:|
| 250,000 | 0.386 s | 0.018 s |
| 500,000 | 1.558 s | 0.038 s |
| 1,000,000 | 6.417 s | 0.078 s |
| 2,000,000 | 25.324 s | 0.156 s |
| 4,000,000 | 103.796 s | 0.316 s |

* `aerc pack -L 12` on the 4 MB file: 96.4 CPU s, exact. Candidate 3 on the same file: 0.18 CPU s.
* Doubling the size costs four times the time. A run holds up to 2^21 positions, so by extrapolation (not run) a 20 MB file of this kind would take about 45 minutes. That matters to anyone who packs data from strangers.
* Fourteen ordinary structured inputs (zeros, periods, Fibonacci, Thue-Morse, counters, runs) are harmless: at most 0.47 s for 4 MiB.

### D4: `make sanitize` fails

* It ends with `limits: FAIL frame 2: CORRUPT`, exit 2, and make stops there.
* The fault is in the test, not in the codec. tests/limits.c replaces long copies by nothing, so the configuration byte of a CM block is read from memory that was never written. AddressSanitizer fills new memory with 0xbe, which is no valid configuration.
* Shown by changing only the fill: 0xbe fails, 0 passes (20 frames), fill switched off passes (150 frames).
* The audit of candidate 3 called this read harmless in practice. Under the sanitizer it is not.

### D5: ring counters

* A slot is `counter % slots`, and the counters have 32 bits. When they wrap, live blocks share a slot unless the number of slots divides 2^32 (`own/wrap.c`: collisions for 12 of the 16 thread counts).
* It takes 2^32 LZA blocks in one frame. Our encoder would need 4 PiB for that; a hostile frame of tiny blocks still needs tens of GB and a raised `-m`. From reading and arithmetic; I did not run such a frame.

## What passed

* Build without warnings. `make test`, `make test-reference`, `make test-math`: exit 0.
* Sanitizer tests that D4 kept from running, started one by one (address and undefined behaviour): lz, oracle, cm, spec, cli, parallel (9,772 checks), test-reference (2,084 checks, 0 failures; 844 damaged or whole frames decoded alike by both decoders, 3,150 refused by both): exit 0. frame and index had passed before the stop.
* My attack on the ring (`own/ring.c`): random frames, whole and damaged, random piece and output sizes, 0 to 16 threads, memory limits, failing allocations, early free, every heap byte counted. 180 cases plain, 60 with address and undefined-behaviour sanitizers, 55 with the thread sanitizer (up to 8 decodes each): 0 bad, no data race reported. A further plain run of 150 cases was stopped early as redundant; it is not counted.
* Failing allocations in the encoder with the same sanitizers: 400 points at level 12 with 3 threads, 232 with 2 threads, 15 at level 10: no leak, no wrong status.

* Level 12 on seven files of `general` (enwik8, mozilla, webster, samba, x-ray, ptt5, xargs.1; raw/threads.log): the same bytes with 1 to 16 and 40 threads, exact with every decoder thread count from 0 to 16 and 40.
  The least `-M` for one thread (found to 64 KiB) also suffices for 2, 3, 5, 7, 8, 10, 12 and 16 threads. Candidates 3 and 4 read each other's files.

## End to end search for D1

Nine contents of about 70 MB, built so that level 10 exceeds its decode budget and swaps in LZA blocks, packed with plain `aerc pack -L 10`. The first block after 64 MiB became
CM in 3 of them, LZA with `sub` = 0 in 2 and BWT in 4. None hit D1. In the two LZA cases the block at the border had been swapped in, so the faulty path is reachable; only `sub` = 1 was missing.
I cannot say how often real files hit it.
The developer reports a failure at byte 67,108,865 with swaps forced (scratch/rc2/ch); I did not repeat that run.

## Memory

* Heap of the level 12 encoder against `aer_encoder_memory`, in MiB; the announced value was never exceeded:

| input | threads | peak | announced |
|---|--:|--:|--:|
| mozilla, 51,220,480 bytes | 1 | 698 | 828 |
| | 4 | 1179 | 2323 |
| | 10 | 2141 | 2561 |
| | 16 | 3102 | 3717 |
| enwik8, first 70,000,000 bytes | 1 | 672 | 1025 |
| | 4, 10, 16 | 2304 | 2368, 2758, 3913 |

* So level 12 needs 2 to 3 GiB on all cores for large files. bench/PROTOCOL.md allows the encoder 1 GiB; RC2_PROTOCOL.md sets no limit for it and only asks for the number.

* Decoder, level 12, peak RSS in MiB with 1 / 10 / 16 threads: enwik8 174 / 174 / 174, mozilla 55 / 84 / 92, webster 129 / 129 / 129, samba 25 / 41 / 45, x-ray 56 / 56 / 56.

## Documents

* README, level 10, "256 MiB of RAM to decode": not true for pipes (D2).
* Every size and time in the documents of this tag is unconfirmed: steps 3 to 6 were not reached.

## For candidate 5

* D1 needs a test that crosses 64 MiB at level 10 with `sub` = 1 in the first block of the second chunk. No existing test does.
* D2 needs a test that packs level 10 from a pipe and unpacks with the default limit.

## Conditions and deviations

* Load was 10 to 67 during these checks, partly from my own parallel runs. The seconds above are CPU time and show growth, not speed.
* I measured nothing against a rival. No commit, push, download or upload; nothing written outside scratch/audit4 except temporary files.
