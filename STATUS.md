# STATUS

Goal: section 0 of AER_COMPRESSION.md. Lead session `t-1797952012-c3f5a8`.

| Gate | State |
|---|---|
| G0 Control | **pass**: bench/PLATFORM.md, bench/PROTOCOL.md, bench/results/, manifests/, FORMAT.md, tasks.csv |
| G1 First useful release | **pass** at tag `g1` |
| G2 Trust | **pass** for C-0.9: 1870 conformance checks with the independent decoder, sanitizers clean, 4.2 GiB stream round-trips at levels 1, 9, 10 |
| G3 Research | **pass**: experiments.csv, research/, bench/INTERACTIONS.md, bench/SURVEY.md. OpenZL not measured (build not approved) |
| G4 Optimization | **pass**: five waves, plateau rule met (four tries in a row below 0.1% on train and val), frozen at tag `rc1` |
| G5 Evaluation | auditor running phase 2 on `rc1`: clean clone, all suites, sealed run |
| G6 Handoff | README, API example, LICENCES.md, experiments.csv, plot script done; DECISION.md waits for G5 |

## Constraints
- Specialists: Claude Opus 5.6 sessions only (no other model CLIs; Fable needs paid credits).
- Only the lead edits FORMAT.md, include/, src/internal.h, Makefile, STATUS.md, tasks.csv, DECISIONS.md, and pushes main.
- `../scratch/SEALED_HOLDOUT` stays closed until the freeze; then the auditor runs it once.

## Last green revision
Tag `rc1`. Level 10: val 5,656,368 against xz-lc4-d64m 7,163,948 bytes (-21.0%), decode 10.80 s of 14.24 allowed (bench/results/raw/c09).
solid-val 5,947,221 (-16.0%), solid-train 4,275,160 (-19.4%). Solid decode CPU depends on host load, see bench/PROTOCOL.md items 7 and 8.

## Next steps
1. Auditor: audit/FINAL.md and holdout rows; merge.
2. DECISION.md, plots, final verdict; close workers.
