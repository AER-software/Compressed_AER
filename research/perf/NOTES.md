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
Later: SSE2 kernels; prefetch of the next byte's slots at the last bit (-3.5% with 16 MiB of slots, about -1% with 2 MiB).

## Result (706bc7e against 1c56245)
`fit.sh`, 17 train files cut to 2 MB, thresholds 242 and 160, one process at a time, load 5-10:

| | flagged | mixed, model 0 | 1 | 2 | 3 |
|---|--:|--:|--:|--:|--:|
| base | 50, 52 | - | 1854, 1766 | - | - |
| now | 62-77 | 1051 | 1268, 1275 | 1412 | 1815 |

Model 1: about -30%. The linear cost model is off by 4-9% rms, up to 22% on one file. An earlier single fit gave 1162 for model 1 and was wrong: repeat fits.
x86-64, scalar to SSE2, Rosetta only: 5040 -> 3100 cycles. `-mavx2` on the SSE2 code was slower there; no AVX2 kernels written.

## Planner constants (FC, mixed_cost), full train, exact bytes, measured decode against the contract 305 n + 8e8 cycles (`budget.sh`)

| build, costs | bytes | files over | worst |
|---|--:|--:|--:|
| base 60,1900,2050,2600,3400 (shipped) | 4,221,291 | 1 of 17 | 1.17 |
| now 75,1051,1270,1412,1815 (plain fit) | 4,071,106 | not computed (11 over the planner's own 300 n + 6e8) | |
| **now 85,1210,1460,1620,2090 (fit + 15%)** | **4,118,303** | 2 of 17 | 1.05 |
| now 90,1370,1650,1840,2360 (fit + 30%) | 4,181,359 | 0 of 17 | 0.97 |

Single decodes, so a ratio near 1 can fall either way. Cost rises with slot table size (1250 cycles at 1 MiB, 1670 at 8 MiB on the same input, under load):
a cost per size code would be more accurate than one constant.

## Format variants (`plan.sh`, costs = fit + 15% less the measured saving of the variant, taken as a constant)

| variant | saving, cycles | train | dev-smoke |
|---|--:|--:|--:|
| none | 0 | 4,118,303 | 800,033 |
| no order-1 map; train weights only if abs(error) > 512/65536 | 70 | 4,100,260 (-0.44%) | 797,554 (-0.31%) |
| no order-1 map | 80 | 4,103,155 (-0.37%) | 798,155 (-0.23%) |
| the first, with match tables a quarter the size | 70 | 4,103,629 (-0.36%) | 797,936 (-0.26%) |
| neither map | 185 | 4,107,313 (-0.27%) | 801,170 (+0.14%) |
| state probabilities fixed | 50-250 | 4,113,457 (-0.12%) | 802,794 (+0.35%) |
| second nibble always in the same 128 bytes | 30 | 4,124,900 (+0.16%) | 802,638 (+0.33%) |

The savings are medians of 9 runs on 1.1 MB with a spread of 10-20%, so differences of 0.1% between rows are not resolved.
Lost outright at equal model: dropping weight set 1 or 3 (+0.4 to 1.4%), skipping state and map updates as well (+0.6 to 4%): 600 fewer instructions, no fewer cycles.
Real files are limited by cache misses and mispredictions, not instruction count.
Value of speed on train: 20% cheaper mixing is worth about 1.4%, 40% about 2.3%, 60% about 2.7%; the floor with model 3 is about 3,997,000.

## No gain (bit-identical)
Coder refill without a branch, both successors read ahead, -O3. Branchless agreement test: also changed payloads, because match-bit row 0 is in use.

## Level 1 (`aer live`), 79,000,000 bytes of train, CPU time, best of 3
pack 160 MiB/s, unpack 685 MiB/s to a file and 837 to stdout, max RSS 4.0 / 3.9 MiB. Meets 100 / 200 MiB/s and 64 / 32 MiB.
Not measured: single small messages, flush latency, real terminal streams.

## Not done
2 bits per step, stretched-domain state maps, single lookup per byte, 24-cell maps, AVX2 kernels, -mcpu builds, real x86 hardware, quiet machine.

# Wave 4 (after C-0.7), 2026-12-23, start 11:25, cap 2 h

Predictions, written before the first run. Keep: train at equal decode budget at least 0.1% smaller and no file more than 0.5% larger.
`size.sh`: the real planner and codec with mixed_cost scaled by the measured ratio, round trip checked. `ratio.sh`: cycles over main, interleaved.

1. Slots. (a) Both nibbles in one 64-byte line (contexts 4 and up). M2 lines are 128 bytes, so no miss saved here: cycles 0%, bytes +0.8%.
   (b) One lookup per byte: the second nibble takes the partner slot of the first (same way, neighbouring line), checked but not searched. Saves about
   half the 4-way searches: cycles -2%, bytes +0.7%. (c) as (b) only for contexts 6, 7, 12 and up: cycles -1%, bytes +0.2%. Expect no keep.
   Adversarial: JSON (ghe-b, swesmith) with many successors per context.
2. State maps. (a) Logistic-domain entry moved by x += (+-LIM - x) >> 7, no table lookup: cycles -4%, bytes +0.5% (wrong scale, weights must repair it).
   (b) Entries fixed for contexts 6 and 7: cycles -1%, bytes +0.1%. (c) 24-cell final map: cycles -0.5%, bytes +0.05%, 2.8 MB less memory.
   Adversarial: binary-like and skewed text (jq.patch), short files (ci-fd.log).
3. Two bits per step. The size-neutral form (three nodes prepared per step) was 7-10% slower before; expect the same. Bound: the encoder knows
   every bit, so encode/decode cycles limit what removing the bit-to-bit dependency can give; two bits per step removes at most half of it.
4. Bit-identical. Next byte's match and flag rows fetched at bit 7 with the guessed byte: -1%. Prefetch on flagged bytes too: -1 to +1%.
   (d) added 11:32, after (b) at equal model gained -0.09% (model 1) and -0.15% (model 3) against the prediction: the maps learn too fast.
   Rate 1/256 to 1/2048 instead of 1/128, all contexts: cycles 0%, bytes -0.2%. And learning only outside a fixed set {0, 1, 2, 3, 6, 7}: cycles -1%, -0.3%.

## Results of wave 4 (worked 11:24-11:36 and 14:51-15:06, load 5-10 for all ratios below)

Cycles: `ratio.sh`, medians of 7-15 interleaved pairs on 1.1 MB. Bytes: `size.sh`, all of train, real planner, unpacked and compared; main = 4,091,162.

| item | cycles over main, models 0/1/2/3 | train | worst file | verdict |
|---|---|--:|---|---|
| 1a. both nibbles in one 64-byte line | - / 0.990 / - / - | +0.70% | gin.tar +2.72% | drop |
| 1b. one lookup per byte, contexts 4 and up | - / 1.003 / - / - | +1.43% | ci-ripgrep.log +3.56% | drop |
| 1c. one lookup per byte, contexts 6, 7, 12 and up | - / 0.991 / - / - | +0.46% | lua.tar +1.06% | drop |
| 2a. logistic-domain maps, rate 1/128 (1/512) | not measured | +3.7 (3.5)% model 1, +6.5 (6.3)% model 3 (*) | | drop |
| **2b. maps of contexts 0, 1, 2, 6, 7 fixed** | 0.985 / 0.967 / 0.974 / 0.969 | **-0.27%** | lua.tar +0.15% | **keep** |
| 2c. 24-cell final map | - / 0.996 / - / 0.999 | -0.015% | openstack.log +0.12% | no gain; saves 2.6 MiB |
| 2d. slower maps, 1/256 ... 1/2048 | 1 (same work) | -0.02 ... +0.68% (*) | | drop |
| 3. two bits per step, size-neutral | - / 1.074 / - / 1.086 | 0 | | drop, see below |
| **4. match entries and flag rows of the next byte at bit 7** | over 2b: 0.986 / 0.972 / 0.943 / 0.972 | with 2b **-0.40%**, 4,075,020 | lua.tar +0.15% | **keep**, bit-identical |
| 4. the same instead of the older prefetch; prefetch on flagged bytes too | - / 1.045; 0.999 | 0 | | drop |

(*) equal model and threshold, 2 MB cuts. Prefetches in the last row were timed at load 17-28 only.
- 1: without any cycle saving on 128-byte lines there is nothing to pay for the collisions. Not covered: CPUs with 64-byte lines, where 1a saves misses.
- 2b: predicted +0.1%, got a gain; the prediction was wrong. Alone, fixing nearly any single map helps (up to -0.15%), fixing all of them costs 0.16% in
  model 1. The set was chosen on 2 MB cuts of train out of about ten sets. With no speed credited it is still -0.10%.
- val, run once, both kept items: 5,753,475 -> 5,739,768, -0.24%, worst file hono.tar +0.25%.
- 3: bound: the encoder, which knows every bit, takes 0.92 of the decoder's cycles (median of 9), so removing the bit-to-bit dependency altogether gives at
  most about 8%, and two bits per step at most half of it, 4%, worth about 0.25% on train. That bound does not reach below 0.1%; the verdict rests on the prototype,
  which was 7-9% slower because the third node of each step is wasted work. A true four-symbol mixer was not built.
- Budget: decoding train as planned takes 28.05 Gcycles against 28.22 on main; over the contract in both: requests.log, 1.12 against 1.15 (one run each).
