# Decode speed of the CM block: working state

Tools (binaries and scratch in `/Users/bene/Compressed_AER/scratch/h`, override with `F`):
`build.sh NAME [cm.c] [flags]` builds `prof.c` around any cm.c; `ab.sh "A B" ROUNDS files` interleaved comparison (use min and median, 7+ rounds);
`same.sh A B DIR` payload identity; `pc.sh BIN FILE` samples PCs by source line (about 20 s); `lat.c` instruction latencies.
All timings: clang -O2, M2 Pro, loaded machine (load 15-25), P-core share 91-100%, cycles from `proc_pid_rusage`.

## Where a mixed byte went at the base revision (1c56245, model 1)
- About 1900-2100 cycles, 4800 instructions, IPC 2.3-2.5. E-cores (QoS background): 1.7x the cycles at half the clock, 3.3x the time.
- xctrace CPU Bottlenecks: useful 30%, processing (latency, memory) 49%, discarded (wrong path) 19%, delivery 2%.
- With no mispredictions and little memory traffic (`loop6k`, matching off) still 1265: the floor is work, not cache misses.
- 1 MiB of slots instead of 4-8 MiB saves about 10%; collapsing the APM rows (no misses there) about 2%.
- Wrong bit guesses 0.55, coder refills 0.24 per mixed byte. Mixing 17% more, predictable, bytes (thr 255 against 242) costs almost nothing in
  total, so the flag-or-mix decision and the match search around the mixer are expensive: they mispredict and wait for ms/ml/fx.
- Start-up: new + reset 3.5-5 M cycles (1-1.5 ms) for 2-8 MB files: irrelevant next to the 0.25 s allowance.
- Two processes running the same binary differ by 10% (page placement in L2 and load). Single comparisons mean nothing.

## Bit-identical changes kept
slot lookup in NEON; sm entry holds probability and stretch; vector error/training/update; slots of a nibble transposed into one 64-bit row
per node; match compare 8 bytes at a time; predicted bit as a branch; prefetch of the next byte's match and flag rows.
No gain: branching on the decoded bit instead of the predicted one, prefetching second-nibble lines from the predicted byte.
