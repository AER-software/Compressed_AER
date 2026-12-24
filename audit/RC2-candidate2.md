# RC2, second candidate: audit

Tag `rc2-candidate2` (dba780f), clean clone, Apple clang 21, 10 cores (6+4), 16 GiB, 2026-12-24, 1-minute load 8-34. First candidate: RC2-candidate1.md.

**Verdict: step 1 fails again, on a narrower defect (D2). D1 is fixed.** As the plan and the order require, the audit stopped there. `SEALED_HOLDOUT2` was not opened: it is still mode 000 and nothing was run on it.
D2 needs an explicit `-M` or `max_memory` below the default. I have not seen it at the default 256 MiB, nor on a file as the encoder writes it. Whether that is worth a third candidate is the lead's decision; I did not take it by opening the holdout.

## D2: with a lowered memory limit, more threads can fail where fewer succeed

Two valid frames, made of blocks from real encoder output (`reference/aer_ref` decodes both), decoded with the unmodified `aerc unpack`:

| frame | blocks | `-M` | decodes with | MEMORY_LIMIT with |
|---|---|---|---|---|
| v6.aer, 24,468,672 bytes | 2 CM, 1 LZA, 1 CM, 3 LZA, 1 BWT, 1 LZA | 116363264 | `-T` 1, 2, 3 | 5, 6, 8, 10, 12, 16 |
| v7.aer, 39,214,400 bytes, only block types of level 12 | BWT, 4 LZA, BWT, 4 LZA, BWT, LZA | 131108864 | `-T` 1, 3, 4 | 5, 6, 8, 10, 16 |

Both decode at the default limit. With several threads v6 needs about 13 MiB more than with one.

* Cause: `dec_block_header` (src/aer.c) makes the input buffer larger than needed if the surplus is below a quarter of the free memory (`want`, "Room for a whole batch at once"). Free memory depends on the threads,
  because the LZA work space does and because `dec_make_room` has or has not just released it. `dec_make_room` never gives the surplus of the input buffer back, so a later BWT block can lack room.
* Checked: in a scratch copy with `want = need` in that line, v6 decodes with 1, 3, 5, 10 and 16 threads, and the search below finds 0 violations in 126,631 frames instead of 81 in 126,398. That proves the cause; what it costs in speed was not measured.
* How often: src/aer.c with the codecs' work stubbed out was run on random block orders. The simulated limits agreed with `aerc` in 12 of 12 checks. With input in pieces of 64 KiB, as `aerc` reads:

| layouts | frames | with a violation |
|---|--:|--:|
| real pieces of all types | 126,398 | 81 |
| real pieces of LZA and BWT blocks | 78,452 | 24 |
| layouts of the level 12 encoder, invented payload sizes | 27,600 | 1,198 |
| layouts of the level 10 encoder, invented payload sizes | 37,350 | 0 |

* None of the generated layouts failed at 256 MiB (about 680,000 over all runs; a frame that had already failed at a lower limit was not tried again there).
* Eight real encoder files (level 12: five mixes of 49 to 67 MB and mozilla; level 10: mozilla and a 64.6 MB mix) need the same limit with 1 to 16 threads. So does everything tests/parallel.c tries, which is why the new test does not see D2.
* The result also depends on how the caller cuts the input: v1.aer needs 110.3 MiB with 1 or 4 threads and 123.4 with 7, 10 or 16 if it is fed block by block, but 110.3 with any number if fed whole or in 64 KiB pieces.

## What passed

| check | result |
|---|---|
| diff of src, include, tests | read in full; apart from D2 no objection. `pack -o` now verifies with the limit of `unpack` and warns if a file needs more |
| build | no warnings |
| `make test`, `make test-reference`, `make test-math` | exit 0 each; fuzz_diff now has BWT frames (6 "rows" cases) |
| D1 files of the first audit | both decode with 1, 6, 7, 10 and 16 threads at the default limit; packed bytes equal to the first candidate's |
| damaged frames, own fuzzer, library with ASan and UBSan | 8,087 cases, 0 wrong; all block types but plain LZ |
| peak of the allocator | never above the limit in the simulated runs |
| lead's address.log | `exit 0`, 9,772 checks |
| lead's thread.log | empty: the run had not finished when this was written, so **no thread sanitizer verdict** |

Not repeated from the first audit: edge sizes, allocation failures, hostile sorter input. The encoder's source changed only in comments of include/aer.h.

## Criteria

| id | verdict |
|---|---|
| C1 size, C2 encode, C3 decode | not measured on holdout2 or in a session of mine (steps 2 to 7 not reached) |
| C4 developer data, C5 decode deficit | not measured |
| C6 exactness | no wrong output found. D2 is a refusal of valid frames that depends on the thread count, below the default limit |
| C7 memory | not measured per row |
| C8 rivals | not measured by me |

## R23: does the argument that C1 and C3 exclude each other hold?

**Only for this implementation as measured, not "with these block types".** frontier.c is correct for what it computes and its numbers repeat exactly from the committed sessions: 0.751 s, 0.555 s, 76,122,719 bytes.

* The step from "0.751 s extra" to "C1 and C3 could not both hold" assumes that a BWT block cannot be decoded with better use of the cores. The same sessions show that it uses them badly: the cheapest choice of files that passes C1
  adds 0.751 s of wall time but only 3.47 s of CPU time (each a minimum of its own).
* With the lead's own 8 core equivalents (R18), 3.47 s of CPU is 0.43 s, below gzip's 0.555 s. Counting all CPU time of the files that keep BWT blocks gives 4.56 s, or 0.57 s: 3% above gzip, which the protocol calls not separable.
* With the LZA part included (1.67 s of CPU) the bound is 5.14 s, or 0.64 s. That still misses C3, by 16% instead of a factor of 2.5, and rests on the figure of 8, which is an estimate and not a measurement.
* So C3 is out of reach for the code as it stands, and a perfectly parallel version of it would probably still miss narrowly. "Exclude each other" and "even if LZA took no time at all" are stronger than the data. The NOTES entry names some of these limits; the ledger row does not.
* The two sessions are separate runs (load 10.1-12.7 and 8.7-16.3), so the differences between them carry noise that is not stated.

## Before the next candidate

1. Make the size of the input buffer independent of the threads, or let `dec_make_room` release its surplus when no batch is collected.
2. Test the rule itself, not single files: random orders of CM, LZA and BWT blocks, the least limit of one thread, then 2 to 16 threads there. own/sim2.c does several thousand frames per second.
3. Soften the ledger row R23.
4. Or state in FORMAT.md or aer.h that the memory needed may depend on the threads, and drop the rule. That is a decision about the requirement, and it has to be made before the holdout is opened.

Harness: /Users/bene/Compressed_AER/scratch/audit2/own (sim2.c, compose.c, feed.c, room.c, bound.py, v6.aer, v7.aer, pc/).
