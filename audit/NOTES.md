# Audit notes (worker I) - resume here
- Phase 1 is complete: audit/PHASE1.md. Idle until the lead names the frozen commit for phase 2.
- `sh audit/build.sh OUT [flags]` builds diff, mix, plan, api, reset_dos, wrap. UBSan needs no exceptions since 9223bd1.
- `audit/runq.sh DIR` runs DIR/jobs/*.sh one at a time. A background call lives 2 h at most: keep a queue shorter, or restart it.
- Phase 2: run diff/mix long first, then wrap (4160 MiB), gcc-14, x86_64, exchange.sh, sanitize (20 min), val table, solid-*, sealed run last and once.
- mix.c must follow the format's restart rule (`born`), diff.c the reset spacing of aer.h.
- Never open scratch/SEALED_HOLDOUT before the explicit message, nor scratch/b/dl-holdout at all.
