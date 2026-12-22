# CM block (type 3): working state

- Codec: `src/entropy/cm.c`, `cm.h`. Normative text: `SPEC-CM.md` (proposed FORMAT.md section 6). `tests/entropy/spec.c` is a
  second decoder written from that text; any format change must be made in all three, and the vectors in 6.10 redone
  (build spec.c with `-DSPEC_VECTORS`).
- Component values: `ABLATION.md`, from `ablate.py`, which patches the shipped source. Backend comparison: `BACKENDS.md`, `backends.c`.
- `cmtest.c`: driver. `full.sh LABEL DIR`: verified runs against rivals (`scratch/f/base3.txt`). `cost.sh`: cycles per flagged and mixed byte.
  `prof.sh`: profile by source line.

## Results (payload + 8 bytes per 16 MiB block; decoded and compared)

| set | bytes in | model 1, thr 242 | planner, 300 cycles/byte | best rival |
|---|--:|--:|--:|--:|
| train (tuned on) | 79,667,908 | 4,108,143 | 4,330,748 (prototype) | bzip3 5,432,700 |
| val (confirm only) | 107,323,298 | 5,713,065 | 5,918,547 | xz lc4 128m 7,163,948 |

## Open

- **Decode time misses the target.** 10 s per 100 MiB is about 300 cycles/byte. Val: 518 cycles (172 ns) at thr 242, 396 (129 ns)
  with the planner, on a loaded machine. A mixed byte costs about 2000 cycles, so a file with more than about 13% mixed bytes cannot
  reach it: 7 of 16 val files and 8 of 17 train files exceed it at the fastest setting. The caller must decide what to do when
  `aer_cm_choose` returns 0.
- No quiet-machine timing. No SSE kernels: x86-64 uses the scalar path. Its tests pass under Rosetta with payloads identical to
  arm64; no real x86 machine was used and its speed is unknown. No coverage-guided fuzzing yet.
- Frame layer duties: if a CM payload is not used (encode returned 0, or RAW is smaller) the next CM block needs RESET. Blocks of other types only
  advance the position.
- The machine is shared: judge speed by cycles, and repeat runs.
