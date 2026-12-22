# STATUS

Goal: section 0 of AER_COMPRESSION.md. Lead session `t-1797952012-c3f5a8`.

| Gate | State |
|---|---|
| G0 Control | in progress |
| G1 First useful release | in progress |
| G2 Trust | not started |
| G3 Research | not started |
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
None yet.

## Resume
Read tasks.csv, run `git worktree list`, call `diri_list_children`, then continue the active rows.
