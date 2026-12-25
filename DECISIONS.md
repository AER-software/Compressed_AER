# Decisions

| # | Date | Decision | Reason |
|---:|---|---|---|
| 1 | 2026-12-22 | Repository root is `compressed-aer/`, worktrees in `../wt`, scratch in `../scratch`. | `$HOME` is itself a Git repository with another remote; a dedicated repository avoids touching it. |
| 2 | 2026-12-22 | Push to `CindeaBenedict/Compressed_AER` is allowed. | The user's instruction overrides section 0.2 item 7. No other remote. Commits carry only the user's identity. |
| 3 | 2026-12-22 | All specialists are Claude sessions. | No Codex, Gemini or other CLI is installed. Audit independence is by session, not by model family. |
| 4 | 2026-12-22 | v1 compresses one byte stream; snapshots use `tar`. No built-in directory format. | Section 5 wants byte compression distinct from directory metadata, and competitors then see the same bytes. |
| 5 | 2026-12-22 | Vendored unmodified xxHash (BSD-2) for checksums. | Section 5 asks for maintained integrity primitives. No other library in the release build. |
| 6 | 2026-12-22 | Archive direction: long-match removal, then a context mixer whose cost is set from the residual size. | Budget of 10 s / 100 MiB is about 330 cycles per byte at 3.5 GHz. Dedupe frees decode time for a stronger model on the rest. Hypothesis H1, untested. |
| 7 | 2026-12-22 | No seek table; RESET blocks are skippable restart points. | Block lengths already allow skipping, so a table would only cost bytes. |
| 8 | 2026-12-22 | History starts W bytes before the current block, not before each position (C-0.2). | One bound check per match and one `lo` for encoder and decoder; the per-position rule contradicted `src/internal.h`. |
| 9 | 2026-12-22 | Workers A and F moved from Fable 5.2 to Opus 5.6. | Fable 5.2 asked for paid usage credits; section 0.2 forbids enabling paid overages. |
| 10 | 2026-12-22 | CM block adopted as section 6 (C-0.4). Level 10 (default) plans model and threshold to 300 cycles per byte plus 600 M cycles per file; level 11 has no plan. | The primary budget is 10 s per 100 MiB plus the 0.25 s start-up allowance that bench/PROTOCOL.md fixed before any measurement. No limit was relaxed. |
| 11 | 2026-12-22 | If even the fastest CM setting exceeds the plan, level 10 still uses it. | The protocol judges CPU over a split. Such files are reported individually, not hidden. |
| 12 | 2026-12-22 | H1 revised: no LZ tokens in front of the mixer; the decoder predicts the match and one flag codes the byte. | F measured explicit tokens larger on 5 of 5 files (ABLATION.md). |
| 13 | 2026-12-22 | No second static entropy coder in the format. | rANS o0 saves 0.9% over Huffman in LZ blocks, o1 loses 7% (BACKENDS.md). |
| 14 | 2026-12-22 | Rice, wavelets, LOCO and lane transforms stay out of the codec; structure enters only as mixer contexts. | research/space/DECISION.md and research/structure/RESULTS.md. |
| 15 | 2026-12-23 | C-0.6: at least 65536 content bytes between two starts of the CM state. | Audit finding 4: 7 stored bytes per block could cost milliseconds. Now `max_output` bounds decode time. |
| 16 | 2026-12-23 | Level 10 buffers and plans the whole window of input before the first block. | One probe of the match stage gives exact counts for every model and threshold; the first-block plan missed the solid budget (137%). |
| 17 | 2026-12-23 | `pack -o` decodes the result before publishing it. | An LZ encoder bug (fixed in 384d3d2) produced archives that would not unpack. |
| 18 | 2026-12-23 | No more format changes before the release candidate; later ideas go to the "next experiment" list. | G5 needs a frozen candidate. |
| 19 | 2026-12-23 | Level 10 plans for 90% of the decode budget (270 cycles per byte, 540 M per file). | On the loaded machine 300 cycles gave 97% on val and 108% on solid-val. Costs about 1% in size. |
| 20 | 2026-12-23 | CM blocks default to 1 MiB; the model is saved before a near-random block and restored if it ends up RAW. | bench/OPERATIONS.md: the first output byte took 5-6 s with 16 MiB blocks. |
| 21 | 2026-12-23 | Entry 18 reopened: section 6 changed three more times (C-0.7 to C-0.9) before the freeze. | Measured, untried gains above 0.1% remained, so the plateau rule of the brief did not hold. Now it does: four distinct tries in a row below 0.1% on train and val (research/entropy/EXPERIMENTS.md, W5). |
| 22 | 2026-12-23 | At levels 10 and 11 RESETs are at least 65536 bytes apart, whatever `reset_blocks` asks. | The model may not start again sooner; blocks in between would be stored RAW (audit finding 14). |
| 23 | 2026-12-23 | The realignment idea (worker G's candidate) is in the codec, in a simplified form. | -0.15% on train; prior art exists, no novelty claim (research/structure/RESULTS.md). |
| 24 | 2026-12-23 | Frozen: tag `rc1`, contract C-0.9. Primary candidate level 10, baseline xz-lc4-d64m carried from val. No change of codec, format or planner after this. | All suites green on this revision; plateau reached (entry 21). |
| 25 | 2026-12-24 | The archive claim of level 10 is limited to developer data. | On general files it needs 257% of the decode limit; kanzi level 7 is the best eligible codec there (bench/results/general.md). |
| 26 | 2026-12-24 | The first "COMPLETE" was withdrawn, missing parts of sections 1, 3, 4, 6 and 8 were measured. | The gate review found them undeclared (audit/GATES.md). The codec did not change. |
| 27 | 2026-12-24 | RC2 adds block types 4 (LZA) and 5 (BWT), level 12 and threads; level 10 may use the new types. Contract C-0.10. | R05 to R18 in research/rc2/ledger.csv. rc1 stays as it is; rc1 decoders refuse the new types with UNSUPPORTED. |
| 28 | 2026-12-24 | Level 12 keeps regions of 16 MiB. | R20: smaller ones cost 1.5 to 1.8 MB on general, more than the margin over LZMA2. |
| 29 | 2026-12-24 | No reversible transforms in the format. | R22: 0.11% on general; a table codec would gain far more there (R19). |
| 30 | 2026-12-24 | C3 is given up for this design, not redefined. | R18, R23: any choice of blocks that passes C1 costs more time than gzip has. |
| 31 | 2026-12-24 | The first candidate was withdrawn before the sealed set was opened. | Audit finding D1: idle work space made `unpack` refuse valid files on many cores. Fixed, with a test that fails on the old code. |
| 32 | 2026-12-24 | LZA blocks are read ahead by threads that live as long as the decoder; the calling thread copies. | R27, R28: a quarter less wall time and less memory than batches with threads of their own. |
| 33 | 2026-12-24 | The match finder of LZA is an index sorted by content (74 bytes), not hash chains. | R33, R36: denser than exhaustive chains at a fraction of their time. It costs encoding time, so C2 moves away while C1 gets a margin. |
| 34 | 2026-12-24 | Parser prices settle on an eighth of a block before the whole is parsed. | R35, R39: the first literal of a run was never charged for its length; after the repair passes converge, and early ones need little data. |
| 35 | 2026-12-24 | The margin on C1 is kept, not spent on decoding speed. | With BWT blocks on the cheapest files only, decoding would still miss C3 and encoding would get slower. |
| 36 | 2026-12-25 | Candidate 4 was withdrawn before holdout3 was opened. | The audit found wrong content at level 10 above 64 MiB, present since candidate 3. Fixed: such a block never codes differences. |
| 37 | 2026-12-25 | The history from the licence commit on was rewritten to drop one trailer line of its message; no file content changed. | Owner's decision. Audit reports keep the old hashes: 9cec71b, dba780f, f9ae33a, 857e381, 5273390, 8d401c1 (candidate 5) are now 0b320d1, dfdc1e6, f6d8347, 4426569, d3a880d, 40cc7d1. |
| 38 | 2026-12-25 | RC2 stays unresolved with candidate 5: C1 met narrowly, C2 and C3 missed. No criterion was changed. The bound between C1 and C3 (R23, R26) is replaced by R41. | audit/RC2-candidate5.md. The old bound described an older decoder and parser. |
| 39 | 2026-12-25 | RC2 stays unresolved with candidate 6: C1 met, C2 and C3 missed. No criterion was changed. The code is left as audited. | audit/RC2-candidate6.md. The repair of the crash is confirmed. C2 is counted as missed although general and the repeat fall within 10%, because the planned run on holdout4 does not and no run shows a separable lead. |
