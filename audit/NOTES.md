# Audit notes (worker I) - resume here
- Scratch: ../../scratch/i (h = harness builds, clone = clean clone, build_logs, plan, q = job queue).
- Harnesses: `sh audit/build.sh OUT [flags]` builds diff (encoder differential), mix (deep-state frames + mutants), plan (level 10 plan of a frame).
- Queue: `audit/runq.sh scratch/i/q`, jobs are q/jobs/*.sh, results q/logs/summary.
- Never open scratch/SEALED_HOLDOUT, nor scratch/b/dl-holdout (seen by name only).
## Findings so far
- aer.c:268 cycles - spent wraps after overspending: strongest model chosen after a RAW block or with -r. CONFIRMED (scratch/i/plan/mix12).
- spent also counts blocks stored RAW (decoder pays nothing).
- aer_dec_finish TRUNCATED is not sticky (aer.h says errors are).
- bench/smoke.sh is missing: `make bench-smoke` fails.
