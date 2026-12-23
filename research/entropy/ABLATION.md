# CM block: what each component is worth

Codec: `src/entropy/cm.c` as shipped, threshold 242. Each row changes one thing, then encodes, decodes and compares.
Set: 8 files, 17.8 MB, taken from train (`scratch/f/mix`). Reproduce with
`uv run python -I research/entropy/ablate.py FILES`.

Bytes are exact. **Cycles and ns are from a shared machine (load 8-11, three jobs at once), so differences below about
8% are noise.** Example: rows that only blank a context do the same work, yet range from 509 to 611.

| variant | bytes | change | decode cycles/B | ns/B |
|---|--:|--:|--:|--:|
| model 0 as shipped | 969491 | +0.00% | 499 | 169 |
| model 1 as shipped | 946007 | +0.00% | 610 | 207 |
| model 2 as shipped | 935964 | +0.00% | 655 | 223 |
| model 3 as shipped | 923966 | +0.00% | 837 | 282 |
| match: no flags, every byte mixed | 945202 | -0.09% | 1420 | 464 |
| match: no deep path | 945979 | -0.00% | 549 | 184 |
| match: no 16-byte table | 960923 | +1.58% | 560 | 185 |
| match: no 6-byte table | 968823 | +2.41% | 579 | 188 |
| match: pointer dropped on a miss | 950804 | +0.51% | 521 | 171 |
| flag: weights fixed | 975054 | +3.07% | 548 | 188 |
| flag: weights not selected by byte class | 948474 | +0.26% | 598 | 205 |
| flag: weights not selected by field | 948571 | +0.27% | 568 | 193 |
| flag: no field predictor | 948527 | +0.27% | 492 | 161 |
| field: no numeric delta (key context everywhere) | 950560 | +0.48% | 476 | 152 |
| field: mixer sets not selected by it | 947495 | +0.16% | 430 | 133 |
| field: pointer off (none of the above) | 953181 | +0.76% | 422 | 132 |
| start: old weights and flag predictors | 947480 | +0.16% | 444 | 139 |
| mixer: final layer not selected | 947496 | +0.16% | 497 | 160 |
| slots: second nibble in its own line for all | 944467 | -0.16% | 502 | 159 |
| slots: no own line at all | 950901 | +0.52% | 412 | 128 |
| states: probabilities fixed | 948537 | +0.27% | 469 | 152 |
| input: match bit predictor off | 956204 | +1.08% | 504 | 164 |
| input: flag-stage opinion off | 946667 | +0.07% | 519 | 171 |
| input: direct order-1 off | 948291 | +0.24% | 498 | 162 |
| input: bias off | 948649 | +0.28% | 507 | 166 |
| mixer: set 0 not selected (partial byte) | 948122 | +0.22% | 504 | 164 |
| mixer: set 1 not selected (match opinion) | 947452 | +0.15% | 502 | 164 |
| mixer: set 2 not selected (previous byte) | 950648 | +0.49% | 492 | 159 |
| mixer: set 3 not selected (known contexts) | 948361 | +0.25% | 553 | 186 |
| mixer: no rate decay | 946902 | +0.09% | 529 | 178 |
| final: no maps | 952004 | +0.63% | 537 | 185 |
| final: order-1 map only | 948284 | +0.24% | 577 | 200 |
| final: expected-byte map only | 947807 | +0.19% | 593 | 208 |
| slots: no check byte | 990206 | +4.67% | 589 | 206 |
| states: last bit not kept | 946598 | +0.06% | 595 | 208 |
| model 1 without context 0 | 948609 | +0.28% | 611 | 215 |
| model 1 without context 1 | 945682 | -0.03% | 597 | 210 |
| model 1 without context 2 | 941902 | -0.43% | 540 | 182 |
| model 1 without context 3 | 944824 | -0.13% | 516 | 171 |
| model 1 without context 6 | 949569 | +0.38% | 528 | 175 |
| model 1 without context 8 | 946624 | +0.07% | 509 | 167 |
| model 1 without context 9 | 959369 | +1.41% | 558 | 192 |
| model 1 without context 10 | 945621 | -0.04% | 561 | 194 |

## Reading it

- Largest: slot check byte 4.7%, trained flag weights 3.1%, the two match tables 2.4% and 1.6%, context 9 1.4%, match bit predictor 1.1%.
- The field pointer and what hangs on it is worth 0.76% here and 84% on a file of counters.
- Mixing every byte would gain 0.09% and cost 2.3 times the cycles. The deep path is worth nothing in bytes; it is there for long repeats.
- A second-nibble line for every context would gain 0.16% for a few percent more cycles: only model 3 and contexts 0-3 have it.
- "Without context i" blanks the context to a constant, which leaves an order-0 context in its place, so a small minus does not mean that
  dropping it helps. Context 2 in model 1 (-0.43% on these 8 files) was not followed up on all of train: the format is frozen.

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
