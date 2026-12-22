# CM block: what each component is worth

Codec: `src/entropy/cm.c` as shipped, threshold 242. Each row changes one thing, then encodes, decodes and compares.
Set: 8 files, 17.8 MB, taken from train (`scratch/f/mix`). Reproduce with
`uv run python -I research/entropy/ablate.py FILES`.

Bytes are exact. **Cycles and ns are from a shared machine (load 8-11, three jobs at once), so differences below about
8% are noise.** Example: rows that only blank a context do the same work, yet range from 478 to 558.
No timing from a quiet machine exists yet.

| variant | bytes | change | decode cycles/B | ns/B |
|---|--:|--:|--:|--:|
| model 0 as shipped | 989888 | +0.00% | 426 | 135 |
| model 1 as shipped | 966228 | +0.00% | 534 | 169 |
| model 2 as shipped | 953707 | +0.00% | 637 | 201 |
| model 3 as shipped | 951353 | +0.00% | 845 | 266 |
| match: no flags, every byte mixed | 962684 | -0.37% | 1617 | 512 |
| match: no deep path | 966141 | -0.01% | 532 | 168 |
| match: no 16-byte table | 981525 | +1.58% | 514 | 162 |
| match: no 6-byte table | 986042 | +2.05% | 581 | 185 |
| match: pointer dropped on a miss | 973546 | +0.76% | 553 | 176 |
| flag: no hashed predictors (2 of 7 left) | 1002170 | +3.72% | 640 | 205 |
| flag: weights fixed | 996377 | +3.12% | 513 | 166 |
| input: match bit predictor off | 984847 | +1.93% | 534 | 170 |
| input: flag-stage opinion off | 966901 | +0.07% | 539 | 171 |
| input: direct order-1 off | 969184 | +0.31% | 537 | 171 |
| input: bias off | 969309 | +0.32% | 507 | 157 |
| mixer: set 0 not selected (partial byte) | 968325 | +0.22% | 522 | 163 |
| mixer: set 1 not selected (match opinion) | 968162 | +0.20% | 546 | 174 |
| mixer: set 2 not selected (previous byte) | 973467 | +0.75% | 512 | 161 |
| mixer: set 3 not selected (known contexts) | 968790 | +0.27% | 522 | 166 |
| mixer: final layer not selected | 968777 | +0.26% | 516 | 164 |
| mixer: no rate decay | 967292 | +0.11% | 505 | 159 |
| final: no maps | 973142 | +0.72% | 487 | 154 |
| final: order-1 map only | 968216 | +0.21% | 491 | 153 |
| final: expected-byte map only | 967098 | +0.09% | 504 | 160 |
| slots: 1 way | 996372 | +3.12% | 467 | 148 |
| slots: 2 ways | 972270 | +0.63% | 484 | 152 |
| slots: no check byte | 1011168 | +4.65% | 522 | 168 |
| slots: second nibble in its own line | 958696 | -0.78% | 562 | 179 |
| states: probabilities fixed | 974645 | +0.87% | 518 | 165 |
| states: last bit not kept | 967350 | +0.12% | 539 | 171 |
| model 1 without context 1 | 973325 | +0.73% | 531 | 169 |
| model 1 without context 2 | 969416 | +0.33% | 537 | 172 |
| model 1 without context 5 | 974069 | +0.81% | 548 | 176 |
| model 1 without context 7 | 976654 | +1.08% | 557 | 179 |
| model 1 without context 8 | 972182 | +0.62% | 558 | 180 |
| model 1 without context 9 | 991049 | +2.57% | 478 | 150 |
| model 1 without context 10 | 969701 | +0.36% | 497 | 157 |
| model 3 without context 0 | 950810 | -0.06% | 841 | 266 |
| model 3 without context 1 | 955217 | +0.41% | 904 | 290 |
| model 3 without context 2 | 956406 | +0.53% | 904 | 291 |
| model 3 without context 3 | 948265 | -0.32% | 895 | 287 |
| model 3 without context 4 | 950626 | -0.08% | 895 | 286 |
| model 3 without context 5 | 952365 | +0.11% | 907 | 292 |
| model 3 without context 6 | 949679 | -0.18% | 930 | 300 |
| model 3 without context 7 | 954223 | +0.30% | 924 | 297 |
| model 3 without context 8 | 951114 | -0.03% | 916 | 295 |
| model 3 without context 9 | 951665 | +0.03% | 913 | 293 |
| model 3 without context 10 | 950041 | -0.14% | 898 | 288 |
| model 3 without context 12 | 950595 | -0.08% | 903 | 290 |
| model 3 without context 13 | 951158 | -0.02% | 896 | 286 |
| model 3 without context 14 | 950991 | -0.04% | 909 | 291 |
| model 3 without context 15 | 950073 | -0.13% | 921 | 297 |
| model 3 without context 16 | 950822 | -0.06% | 916 | 294 |
| model 3 without context 17 | 952397 | +0.11% | 895 | 286 |
| model 3 without context 18 | 952130 | +0.08% | 900 | 287 |
| model 3 without context 19 | 954903 | +0.37% | 880 | 278 |

## Reading it

- The largest gains come from the slot check byte (4.7%), the hashed flag predictors (3.7%), trained flag weights and
  4-way slots (3.1% each), context 9, punctuation + above (2.6%), and the two match tables (1.6% and 2.1%).
- Flags cost 0.37% in size and make decoding three times faster. The threshold moves along that curve.
- The deep path is worth nothing in bytes. It stays for speed on long repeats: a 1.9 MB tar repeated 12 times decodes in
  149-158 cycles/byte with it and 179-181 without (three runs each).
- Giving the second nibble its own line saves 0.8% here and 0.64% on train (4,108,143 -> 4,082,022), for about 3% more
  cycles on average and 5-9% on files that are mostly mixed. Not adopted, because decode time is the target we miss. It is the
  best size-for-time trade left if the budget is relaxed.
- Model 3 is weak on this set (0.25% better than model 2; eight of its contexts each hurt by 0.05% or more). On all of
  train it is 0.9% better than model 2. It is the "no time limit" setting, not a tuned one.

## Bit histories against direct probabilities

Direct variant: each slot node holds a 12-bit probability and a 4-bit count (rate 1/(n+1.5), count capped), so a slot is
32 bytes instead of 16. Model 1, same 8 files:

| slot node | table memory | bytes | change |
|---|---|--:|--:|
| bit history + adaptive state map (shipped) | 1x | 966,228 | |
| direct, count cap 6 | 2x | 978,355 | +1.26% |
| direct, count cap 10 | 2x | 978,621 | +1.28% |
| direct, count cap 15 | 2x | 980,611 | +1.49% |
| direct, count cap 10 | 1x | 989,354 | +2.39% |

It was not faster either (632-691 against 615 cycles/byte in that noisier run; the direct variant had no SIMD work done).

## Models on whole files

Threshold 242, every file decoded and compared. Bytes are payload + 8 per 16 MiB block, without frame header.

| | train, 79,667,908 | change to model 0 |
|---|--:|--:|
| model 0 (4 contexts) | 4,219,726 | |
| model 1 (8) | 4,108,143 | -2.6% |
| model 2 (12) | 4,048,377 | -4.1% |
| model 3 (20) | 4,011,693 | -4.9% |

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
