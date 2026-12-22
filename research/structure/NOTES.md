# Worker G notes (resume here)

- Code in `proto/`: `twostage.c` (task 1), `cm.c` (tasks 2, 3), `anchor.h`, `rc.h`, `tool.c` (split, mutate, rename),
  `rt.sh` (encode, decode, cmp), `cmrun.sh` / `matrix1.sh` (CSV loops). `base.sh` = zstd/xz references.
- Scratch `/Users/bene/Compressed_AER/scratch/g`: binaries, `res/*.csv` raw results, `parts/` and `pv/` tar versions,
  `h/` hostile files. `v/` and `parts/{caddy,clap,vue}.v*` hold wrong splits from an early bug: never use them.
- Hono versions are in `scratch/g/pw`. Configurations were frozen on train before val was run: `-A 512`, `-m 6`, `-x 10` or `-x 255`.
- Status: all four tasks done, val confirmed; see RESULTS.md. Queues used: `scratch/g/q1.sh` (sources), `q2.sh` (logs and references).
- Do not edit a shell script while it is running (it broke the tail of one baseline run; every data row was complete).
