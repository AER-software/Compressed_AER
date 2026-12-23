# STATUS

Goal: section 0 of AER_COMPRESSION.md. Lead session `t-1797952012-c3f5a8`.

| Gate | State |
|---|---|
| G0 Control | **pass**: bench/PLATFORM.md, bench/PROTOCOL.md, bench/results/, manifests/, FORMAT.md, tasks.csv |
| G1 First useful release | **pass** at tag `g1` |
| G2 Trust | passed for contract C-0.6 (1747 conformance checks, sanitizers clean); must be repeated for C-0.7 |
| G3 Research | **pass**: experiments.csv, research/, bench/INTERACTIONS.md, bench/SURVEY.md. OpenZL not measured (build not approved) |
| G4 Optimization | wave 3 running on `f-cm` (research/entropy/EXPERIMENTS.md, section W3); freeze afterwards |
| G5 Evaluation | auditor finishing phase 1 on `i-audit`; phase 2 and the sealed run wait for the freeze |
| G6 Handoff | API example, LICENCES.md, experiments.csv and plot script done; decision memo waits for G5 |

## Constraints
- Specialists: Claude Opus 5.6 sessions only (no other model CLIs; Fable needs paid credits).
- Only the lead edits FORMAT.md, include/, src/internal.h, Makefile, STATUS.md, tasks.csv, DECISIONS.md, and pushes main.
- `../scratch/SEALED_HOLDOUT` stays closed until the freeze; then the auditor runs it once.

## Last green revision
Level 10 at 9223bd1: val 5,783,210 against xz-lc4-d64m 7,163,948 bytes (-19.3%), decode 11.94 s of 14.24 allowed (bench/results/raw/c06).

## Next steps
1. Merge F's wave 3; D updates reference and vectors to C-0.7; full test, test-reference, test-math, sanitize.
2. Remeasure train, val, solid-*; tag `rc1`; send the auditor phase 2 with the tagged commit.
3. Decision memo, plots, tasks.csv, final verdict; close workers.
