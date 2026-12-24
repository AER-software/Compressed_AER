# CM block (type 3): working state

- Codec: `src/entropy/cm.c`, `cm.h`. Normative text: FORMAT.md section 6. `tests/entropy/spec.c` is a
  second decoder written from that text; any format change must be made in all three, and the vectors in 6.10 redone
  (build spec.c with `-DSPEC_VECTORS`).
- Component values: `ABLATION.md`, from `ablate.c`, which patches the shipped source. Backend comparison: `BACKENDS.md`, `backends.c`.
- `cmtest.c`: driver. `full.sh LABEL DIR`: verified runs against rivals (`scratch/f/base3.txt`). `cost.sh`: cycles per flagged and mixed byte.
  `prof.sh`: profile by source line.

## Planner (level 10, `cm_plan` in src/aer.c)

- The encoder waits until its history buffer is full (window + a quarter, 160 MiB at most, or the whole input), counts with a probe-only model
  how many bytes each threshold sends to the mixer, and takes one model, table size and threshold for all of it. Input beyond the buffer keeps
  model and tables and gets an exact threshold per block, against the budget granted so far minus the estimated spend.
- Costs: 106 cycles per flagged byte, 1379 / 1590 / 1989 / 2481 per mixed byte (models 0-3; the older values scaled by paired runs of W3 to W5, under load).
  A cost per table size was tried and lost 0.11%.
- Lowest threshold at which a model is chosen: 0 / 160 / 228 / 228.
- Blocks that will be stored RAW are not charged (`cm_hopeless`): few predicted bytes, looks random, and samples from both ends do not shrink in a
  trial encode. Random data that repeats is still charged. Test: `raw_plan` in tests/frame.c.
- Input over 16 MiB costs more than that. `aerc test`, load 10-15, few runs: +23% with 64 MiB tables, +11% with 8 MiB, +4% with 4 MiB on
  train.solid, about 0 on an easier 48 MB mix. The budget is cut to 74 / 82 / 88% for these table sizes.
- If the threshold would fall below 120 on such input, 8 MiB and then 4 MiB tables are used. Measured on train.solid, as bytes and share of the limit:
  64 MiB, thr 0: 4,276,936, 0.96-1.03; 8 MiB, thr 160: 4,249,154, 0.95; 4 MiB, thr 122: 4,330,767, 0.87.
  On single files (lua.tar, requests.log) smaller tables lost 0.7-1.5% and saved no time, so they are not used there.
- Not built: LZ blocks for stretches that are nearly all mixed. Estimated about 1% smaller than small tables at equal time on train.solid
  (by a script that was not kept in the repository), for a second encoder state and a choice per MiB.

## Results of `aerc pack` (complete files, decoded and compared)

`bench/run.sh`, one job at a time, load 8-13, one run each. Ratio = decode CPU / (0.25 s per file + 95.37 ns per byte).

C-0.9 (waves W4 and W5; experiments in EXPERIMENTS.md, rows in waves.csv). "Before" is C-0.8, main 4b3357c. These runs were made for size, at load 14-20 and
three at a time, so there are no times against the limit; in the same runs the new build took 1.00-1.04 of the time of the old one.

| set | level 10 bytes, before | level 10 bytes | level 11 bytes |
|---|--:|--:|--:|
| train | 4,075,020 | 3,995,763 | 3,799,272 |
| val (confirm only) | 5,739,768 | 5,656,368 | - |
| solid-train | 4,406,170 | 4,275,160 | - |
| solid-val (confirm only) | 6,034,631 | 5,947,221 | - |

Times of C-0.7, one run each at load 8-13, level 10: val 12.15 s (0.854), solid-train 8.26 s (**1.052**), solid-val 9.71 s (0.926).

**The time target is not met on solid-train** in that one loaded run of C-0.7; val and solid-val were inside it. C-0.9 has not been measured alone.

**These times are not repeatable on this machine.** The same solid-train frame, always 61.0 G instructions, gave ratios of 0.87, 0.97, 1.06-1.15
and 1.22 within 40 minutes (22 to 26 G cycles, clock 2.9 to 3.2 GHz); train gave 0.86, 0.89 and 1.05 for identical bytes. `test` and `unpack`
cost the same. Only interleaved runs compare: on solid-train the new planner takes 0.69 of the old one's time (7.64 against 11.07 s).
The large-input factors above were fitted in one of the faster spells, so they are probably too low for a loaded machine. They were not changed after val was seen.

## Open

- Solid eligibility: needs a quiet repeat (PROTOCOL rule 4). If that fails: the fastest CM setting saves only about 2-5% more on solid-train, so
  a guarantee needs LZ blocks (above) or a faster mixer.
- requests.log (train) exceeds its own limit at the fastest setting; only the sum over a split has to fit.
- x86-64 tests pass under Rosetta with payloads identical to
  arm64; no real x86 machine was used and its speed is unknown. No coverage-guided fuzzing yet.
- Frame layer duties: if a CM payload is not used (encode returned 0, or RAW is smaller) the next CM block needs RESET. Blocks of other types only
  advance the position.
- The machine is shared: judge speed by cycles, and repeat runs.
