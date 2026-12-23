# Audit notes (worker I) - resume here
- Phase 1 is complete: audit/PHASE1.md. Idle until the lead names the frozen commit for phase 2.
- `sh audit/build.sh OUT [flags]` builds diff, mix, plan, api, reset_dos, wrap. UBSan needs no exceptions since 9223bd1.
- `audit/runq.sh DIR` runs DIR/jobs/*.sh one at a time. A background call lives 2 h at most: keep a queue shorter, or restart it.
- Phase 2: run diff/mix long first, then wrap (4160 MiB), gcc-14, x86_64, exchange.sh, sanitize (20 min), val table, solid-*, sealed run last and once.
- mix.c must follow the format's restart rule (`born`), diff.c the reset spacing of aer.h.
- Never open scratch/SEALED_HOLDOUT before the explicit message, nor scratch/b/dl-holdout at all.

## Phase 2 (rc1 = eff841f, C-0.9), started 2026-12-23 20:45
- Clone scratch/i/rc1 (audit/ copied in, untracked). Queues q4 q5 q6 (runq.sh, three lanes on E-cores), logs in q*/logs. Harnesses h5, hsan5.
- Protocol judged and sent to the lead before unsealing (clusters, which timings decide, encode repeats, item 6 literal).
- FORMAT section 6 read against src/entropy/cm.c and reference/aer_ref.c: no discrepancy.
- final.sh (size, keep, time), codecs_final.txt, stored.sh, timing.sh. Work dir scratch/i/eval; rehearsal on val.
- val bytes of aerc-10 and xz-lc4-d64m identical to c09. 09-val exit 143 = stopped by me (all 8 codecs, replaced by 12-val with the pair).
- NOT unsealed until every job in q4 q5 q6 has passed.
- All correctness jobs passed (only non-zero exits: 09-val stopped by me; 50-wrap hit the default 4 GiB output limit of `unpack`,
  repeated with -m 5000000000: both levels identical, finding 17).
- **Holdout unsealed 2026-12-23 21:43** after 17 of 17 hashes matched. It is used from now on. Every file is its own project; neutral ids p01..p18.
- Size run: 21:44, output scratch/i/eval/final/{holdout,solid-holdout}, log eval/size.log. Then keep, then time. NEVER run stage size again.
- Size run done 22:11, rows committed in bench/results/raw/holdout/{files,solid}. Next: keep (z/), then time.
- keep done; time stage started 22:23 (pid in scratch/i/eval/time.pid, log eval/time.log, rows eval/final/time). Run once only.
- Timing ended 00:39 (loaded). FINAL.md and README.md written. Phase 2 complete; scratch/i/eval holds a concatenated copy and archives of the holdout.
