# CM block (type 3): working state

Design: one hash-predicted match pointer (16-byte context table, then 6-byte). When the learned
probability that the next byte equals the predicted one is >= FTH/65536, one binary flag codes it;
otherwise, or after a miss, the byte goes through the bitwise mixer. No offsets and no separate LZ stage.
FTH is the size/speed dial. This replaces H1's explicit LZ77 tokens (H1's other half, the mixer, stays).

- `research/entropy/score.sh LABEL [-DX=v]`: tuning set (scratch/f/tune, 10.7 MB of train prefixes).
- `research/entropy/wave.sh`: many variants from stdin, 3 at a time. `mask.sh` turns context lists into CTX masks.
- `research/entropy/full.sh LABEL DIR`: verified round trip of whole files against rivals (scratch/f/base3.txt).
- The machine is shared (load 40-90). Judge by cycles and instructions from proc_pid_rusage; cycles are
  still inflated by contention.
- Rivals measured: 7zz PPMd o16 mem 192m, bzip3 -b128, bsc -b100 -e2 -H20, xz -9e, zstd -22 --long=27,
  kanzi -l 7. Not measured here: zpaq, paq8px; kanzi -l 9 was stopped as far too slow; lpaq8 crashes.
