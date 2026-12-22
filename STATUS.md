# STATUS

Goal: section 0 of AER_COMPRESSION.md. Lead session `t-1797952012-c3f5a8`.

| Gate | State |
|---|---|
| G0 Control | **pass**: bench/PLATFORM.md, bench/PROTOCOL.md, bench/results/, manifests/, FORMAT.md, tasks.csv |
| G1 First useful release | **pass** at tag `g1`: `make test`, `make sanitize` (without test-reference) and the section 0.4 demo exit 0 |
| G2 Trust | in progress: reference decoder needs section 6, format not frozen |
| G3 Research | in progress: A, E, G done; structure contexts being ported into the mixer |
| G4 Optimization | not started |
| G5 Evaluation | not started |
| G6 Handoff | not started |

## Platform
Apple M2 Pro (6P+4E), 16 GiB RAM, macOS 26.6.2, about 414 GiB free. Apple clang 21.0.0, gcc-14.
x86_64 runs through Rosetta. Reference tools installed: gzip, bzip2, xz 5.8.3, zstd 1.5.7, brotli 1.1.0, lz4, libdeflate.
The machine carries other work (load about 8), so timings are exploratory and use CPU time.

## Constraints
- Specialists: Claude sessions only (Codex and other CLIs are not installed).
- Only the lead edits FORMAT.md, include/, src/internal.h, Makefile, STATUS.md, tasks.csv, DECISIONS.md, and pushes.
- `../scratch/SEALED_HOLDOUT` is not opened by anyone before the candidate freeze.

## Last green revision
CM integrated (level 10 default). `make test` and the sanitizer build pass. `make test-reference` fails on CM frames until D implements section 6.
Best eligible rival on val: xz lc=4,pb=0,dict=64MiB,nice=273 at 7,163,948 bytes; 3% target means at most 6,949,029.

## Resume
Read tasks.csv, run `git worktree list`, call `diri_list_children`, then continue the active rows.
