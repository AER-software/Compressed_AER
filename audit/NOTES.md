# Audit notes (worker I) - resume here
- Scratch: ../../scratch/i (h = harness builds, clone = clean clone, build_logs, plan, q = job queue).
- Harnesses: `sh audit/build.sh OUT [flags]` builds diff (encoder differential), mix (deep-state frames + mutants), plan (level 10 plan of a frame).
- Queue: `audit/runq.sh scratch/i/q`, jobs are q/jobs/*.sh, results q/logs/summary.
- Never open scratch/SEALED_HOLDOUT, nor scratch/b/dl-holdout (seen by name only).
## Findings so far
- Findings are in audit/PHASE1.md (draft until the queue in scratch/i/q is empty; @@..@@ marks open parts).
