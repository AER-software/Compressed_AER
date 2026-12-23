# CM block: what each component is worth

Codec: `src/entropy/cm.c` as shipped, threshold 242. Each row changes one thing, then encodes, decodes and compares.
Set: 8 files, 17.8 MB, taken from train (`scratch/f/mix`). Reproduce with
`cc -std=c17 -O2 research/entropy/ablate.c -o build/ablate-tool && build/ablate-tool FILES` (codec of tag rc1, C-0.9).

Bytes are exact. **Cycles and ns are from a shared machine (load 8-11, three jobs at once), so differences below about
8% are noise.** Example: rows that only blank a context do the same work, yet range from 406 to 430.

| variant | bytes | change | decode cycles/B | ns/B |
|---|--:|--:|--:|--:|
| model 0 as shipped | 943652 | +0.00% | 315 | 95 |
| model 1 as shipped | 917299 | +0.00% | 366 | 111 |
| model 2 as shipped | 907431 | +0.00% | 401 | 121 |
| model 3 as shipped | 899749 | +0.00% | 570 | 177 |
| match: no flags, every byte mixed | 918014 | +0.08% | 1129 | 344 |
| match: no deep path | 917347 | +0.01% | 401 | 124 |
| match: no 16-byte table | 931226 | +1.52% | 419 | 136 |
| match: no 6-byte table | 931653 | +1.56% | 406 | 124 |
| match: pointer dropped on a miss | 923317 | +0.66% | 421 | 133 |
| flag: weights fixed | 948645 | +3.42% | 384 | 120 |
| flag: weights not selected by byte class | 919290 | +0.22% | 421 | 132 |
| flag: weights not selected by field | 918042 | +0.08% | 410 | 128 |
| field: no numeric delta (key context everywhere) | 921097 | +0.41% | 414 | 131 |
| field: pointer off (none of the above) | 921506 | +0.46% | 407 | 128 |
| start: old weights and flag predictors | 919990 | +0.29% | 377 | 116 |
| mixer: final layer not selected | 917858 | +0.06% | 405 | 126 |
| slots: second nibble in its own line for all | 915266 | -0.22% | 439 | 137 |
| slots: no own line at all | 921176 | +0.42% | 404 | 127 |
| states: probabilities fixed | 919375 | +0.23% | 377 | 116 |
| input: match bit predictor off | 936335 | +2.08% | 390 | 119 |
| input: direct order-1 off | 919786 | +0.27% | 394 | 121 |
| input: bias off | 920556 | +0.36% | 432 | 135 |
| mixer: set 1 not selected (match opinion) | 917334 | +0.00% | 429 | 134 |
| flag: weights not selected by column | 919068 | +0.19% | 426 | 133 |
| flag: no field predictor | 918845 | +0.17% | 424 | 132 |
| field: mixer sets not selected by it | 917827 | +0.06% | 417 | 130 |
| match: no realignment after a miss | 917790 | +0.05% | 419 | 131 |
| input: run predictor off | 921826 | +0.49% | 436 | 137 |
| mixer: set 0 not selected (partial byte) | 923502 | +0.68% | 451 | 141 |
| mixer: set 0 not selected (quote, byte class) | 923270 | +0.65% | 433 | 136 |
| mixer: set 2 not selected (byte classes, match length) | 928789 | +1.25% | 459 | 146 |
| mixer: set 3 not selected (runs, field, known contexts) | 919050 | +0.19% | 440 | 138 |
| mixer: set 3 not selected by the run predictor | 918203 | +0.10% | 437 | 137 |
| mixer: trained on every bit | 918643 | +0.15% | 415 | 129 |
| states: no fixed probabilities | 919767 | +0.27% | 426 | 132 |
| final: no map | 921264 | +0.43% | 414 | 129 |
| final: map only | 922928 | +0.61% | 426 | 133 |
| slots: no check byte | 954536 | +4.06% | 416 | 129 |
| states: last bit not kept | 917529 | +0.03% | 440 | 139 |
| model 1 without context 0 | 917117 | -0.02% | 429 | 135 |
| model 1 without context 1 | 917362 | +0.01% | 430 | 135 |
| model 1 without context 3 | 922093 | +0.52% | 413 | 129 |
| model 1 without context 6 | 920038 | +0.30% | 418 | 131 |
| model 1 without context 8 | 918659 | +0.15% | 416 | 130 |
| model 1 without context 9 | 927346 | +1.10% | 406 | 126 |
| model 1 without context 10 | 915960 | -0.15% | 415 | 128 |
| model 1 without context 12 | 917615 | +0.03% | 409 | 126 |

## Reading it

- Largest: slot check byte 4.1%, trained flag weights 3.4%, match bit predictor 2.1%, the two match tables 1.6% and 1.5%, weight set 2 1.3%, context 9 1.1%.
- The field pointer is worth 0.46% here; an earlier version measured 84% on a file of counters.
- Mixing every byte would save nothing (+0.08%) and cost three times the cycles. The deep path is worth nothing in bytes; it is there for long repeats.
- A second-nibble line for every context would gain 0.22%: only model 3 and contexts 0-3 have it.
- Weight set 1 (match opinion) is worth 0.00% in model 1 on these files: a candidate for removal in a later format.
- "Without context i" blanks the context to a constant, which leaves an order-0 context in its place, so a small minus does not mean that
  dropping it helps. Context 10 in model 1 (-0.15%) was not followed up: the format is frozen.

## Bit histories against direct probabilities

Direct variant: each slot node holds a 12-bit probability and a 4-bit count (rate 1/(n+1.5), count capped), so a slot is
32 bytes instead of 16. Model 1, same 8 files:

| slot node | table memory | bytes | change |
|---|---|--:|--:|
| bit history + adaptive state map (first version, before the W2 contexts) | 1x | 966,228 | |
| direct, count cap 6 | 2x | 978,355 | +1.26% |
| direct, count cap 10 | 2x | 978,621 | +1.28% |
| direct, count cap 15 | 2x | 980,611 | +1.49% |
| direct, count cap 10 | 1x | 989,354 | +2.39% |

It was not faster either (632-691 against 615 cycles/byte in that noisier run; the direct variant had no SIMD work done).

## Tried on the prototype and dropped

Measured before the final context sets, so only the direction carries over (base 954,435): a second input per context
+0.24%; order-2 map instead of the expected-byte map +0.08%.
Explicit LZ77 tokens instead of the predicted pointer were larger on all five files tried (token cost estimated by order-0 entropy):

| file | pointer (shipped design) | LZ77, all matches | LZ77, matches >= 64 only |
|---|--:|--:|--:|
| apache | 76,362 | 176,001 | 138,274 |
| express | 99,125 | 118,057 | 111,327 |
| fzf | 314,226 | 332,791 | 322,600 |
| ghe-a | 115,595 | 137,471 | 124,828 |
| requests | 603,248 | 644,986 | 619,167 |
