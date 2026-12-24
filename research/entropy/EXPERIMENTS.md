# CM block: experiments of the second round (W2, format draft 0.4 -> 0.5)

Tuned on train only; bytes are exact, decoded and compared. "Equal time" = planner on, same decode budget.
Stopping rule: three distinct tries below 0.1%.

| idea | hypothesis, bound | result on train | adversarial case | decision |
|---|---|---|---|---|
| numeric delta, column and JSON key contexts, field pointer | numbers and keys repeat by field, not by distance; prototype 0.2-0.4% per context | -1.24% together | counters.csv -84%, random_numbers.csv -2.5%, random.bin +0.08% | adopted |
| field state selects mixer sets 0 and 3 | the pointer's reliability should choose the weights | part of the above; 0.16% in the ablation | odd_quotes.txt -0.29% | adopted |
| expected-byte map weighted 2, order-1 map 1 | the second map is the better one | -0.11% | bash.bin +0.01% | adopted |
| flag weights by class of last byte, then also of predicted byte | hits after digits and after letters differ | -0.18%, then -0.25% | same files as above | adopted |
| aligned old byte: context 10 = (q, c1, miss) | after a miss the old byte still tells the substitution | part of the first row | same | adopted |
| small files: better start constants | full primed state gives -5.3% on 48 KB pieces, 3.5 points of it from an order-1 table, that is, shipped data | model 0 -2.5%, 1 -0.5%, 2 -0.5%, 3 -3.2% on 34 pieces | not checked piece by piece | constants adopted, table rejected |
| model 3 context set | eight contexts hurt by 0.05% or more | -2.5% at level 11 together with all of the above | bash.bin -0.87% | adopted |
| field's byte as expected byte | could replace a missing match | 0 | - | rejected |
| state maps also selected by the expected bit | sharper statistics | +1.2% (dilution) | - | rejected |
| match hash shorter or longer; learning rates up or down | current values may be off | worse both ways | - | rejected |
| second-nibble line for all contexts | fewer collisions | -0.5% at equal model, more cycles | - | only in model 3 |

Not tried: realigning the pointer after an insertion, coverage-guided search over context sets.

Two faults found on the way, both fixed and tested: a mixed byte equal to the predicted one after its flag said "miss" was accepted (two
payloads for one content); the field comparison survived when the pointer left the window inside a number, against the specification.

# W3: the last wave (format draft 0.6 -> C-0.7), 2026-12-23

Start 9223bd1. Same rules for every item: planner on, same decode budget, all 17 files of manifests/train.csv whole, decoded and compared.
Keep when train falls by at least 0.1% and no file grows by more than 0.5%. "Predicted" was written before the first run of the item.
Cycle costs come from interleaved runs of the old and the new build at the same model and threshold; the planner cost of a
model is multiplied by the median ratio, so a saving that was not measured is not credited.

**1. No order-1 map; weights trained only if abs((y << 16) - pf) > 512.** Hypothesis: the order-1 map repeats what the order-1 input
already gives, and training on bits that are already right costs time for nothing. Predicted -0.44% (measured by H on the codec before W2);
bound: the 0.24% that the order-1 map was worth at equal model in the ablation must be repaid by speed. Adversarial: text with skewed
bytes (jq.patch), short files (ci-fd.log). Go.

**2. Context sets of models 0-2.** Hypothesis: a context that is blanked and leaves an order-0 context gains 0.43% in model 1, so the set was
not at a local optimum. Predicted -0.4% for files planned with model 1, less for others; bound: about the gap between model 1 and 2, 1.1%.
Adversarial: files where the removed word context matters (lua.tar, swesmith). Risk: overfitting 8 files; confirmed on all of train. Go.

**3. Second nibble in its own line for models 2 and 1.** Hypothesis: fewer collisions, more cache misses. -0.16% (model 1) and about -0.5% (all) at equal
model; cost 3-5% cycles, worth 0.2-0.4%. Predicted between -0.1% and +0.2%: probably a revert. Adversarial: large files with full tables. Go, cheap.

**4. Realignment after a miss.** Hypothesis: after an insertion or deletion the right byte is a few positions away and is found before the 6-byte
hash can. Bound: -1.0 to -1.5% on source tars in the testbed (m6 against m5), 0 on logs; our 6-byte hash and field pointer already recover part.
Predicted -0.3%. Adversarial: substitution-only edits (+0.87% there), random numbers in columns. Go.

**5. Costs per table size.** Hypothesis: one constant per model over-charges small tables and under-charges large ones. Changes no payload rule. Predicted
-0.1 to -0.3% on small files, a loss on large ones, about 0 in total. Bound: the difference between plans with -20% and +20% cost, about 1.4%. Go.

## Results of W3

Train, all 17 files, start 4,118,212. "Alone" = the final codec against the final codec without that one item, each at its own measured cost.

| item | train alone | worst file | cycles per mixed byte | verdict |
|---|--:|---|--:|---|
| 1. no order-1 map, p = (pf + 3 p2 + 2) >> 2, no training below an error of 1024 | -0.23% (when added) | apache.log +0.16% | 0.96 | keep |
| 2. model 1: context 12 for 2; model 2: context 17 for 2; model 0 unchanged | -0.12% | swesmith-a +0.35% | 1.008, 1.008 | keep |
| 3. second nibble in its own line, model 2 (and 1) | +0.07% (+0.23%) | gains on tars, losses on JSON | 1.09, 1.13 | revert |
| 4. realignment | -0.15% | swesmith-b +0.08% | 1.01 | keep |
| 5a. a model above 1 only if its threshold reaches 228, not 160 | -0.20% | click.tar +0.18% | - | keep |
| 5b. cost by table size (95 to 103%) | +0.11% | fzf.tar +0.58% | - | revert |
| 5c. blocks that will be RAW are not charged | 0, identical output | - | - | keep, bug fix |

- 1: H's form (equal weights, gate 512, a branch) gave -0.24% too, but the branch cost 4-5% of the time; masking the rate costs nothing. Gates of 0, 512, 768, 1024:
  -0.10, -0.20, -0.21, -0.23%.
- 2: the greedy search on 2 MB cuts wanted two swaps per model (-0.28% each there). On whole files the second swap cost JSON up to 1.2%, so one was kept.
  At equal threshold on whole files: -0.21% and -0.27%. Model 0 is a local optimum: no swap gains more than 0.01%. The verdict depends on the cost ratio: with
  an earlier, noisier ratio of 1.03 the gain was 0.08%.
- 4: far below the testbed's 1%, because the 6-byte hash and the field pointer already recover most breaks. Seven variants of its constants (window 20-60, 24 or 48
  bytes, start at length 1, 4, 6, final length cap) all lie within 0.01%. A match of 3 bytes instead of 4 loses 0.1%. Adversarial, model 1: bash.bin +0.07%, random_numbers.csv
  0.00%, odd_quotes.txt -0.01%.
- 5b: the same file costs 9-17% more with 64 MiB of tables than with 4 MiB, but over natural file sizes the averages differ by only 4%.
- 5c: text behind 4 MiB of random bytes, bytes for the text: lua.tar 335,349 -> 302,803; gin.tar 134,992 -> 115,526; ghe-a.jsonl 121,082 -> 103,804;
  linux.log 62,257 -> 52,705.
- Level 11 does not gain: train +0.05% (3,893,851 -> 3,895,946), with about 5% less decode time.

Costs were measured on a loaded machine (load 11-33), as ratios of interleaved pairs of runs, 56-70 pairs for models 1 and 2 (pairing script not kept in the repository; the ratios cannot be recomputed from it): 0.959 [0.948, 0.988]
and 0.973 [0.961, 1.001] against the start; models 0 and 3 medians of 7 and 5 runs, 0.956 and 0.924. The constants were scaled by these, model 3 only by 0.96.

# W4: strongest remaining modelling hypotheses (C-0.7), 2026-12-23

Start e3761bd (codec of dd782d9), train level 10 4,091,162. Everything in this part above "Results" was written before the first run.
Step one is a screen at equal model on the 8 files of `scratch/f/mix`, extra cost ignored, so it is an upper bound of what the item can give in the planner.
Below 0.1% there the item is dead. Survivors: all of train, planner on, cost measured in interleaved pairs. Keep rule as in W3.

**1. A second input per context from the confidence of the bit history.** stretch(p) says how skewed a state is, not how often it was seen; an unseen state
adds its learned prior to the sum as if it were evidence. Variants: (a) added input (p - 1/2); (b) added input stretch(p) only for states that saw one symbol;
(c) stretch(p) scaled by n / (n + 1.5), 0 when unseen, *instead of* the plain one, free in time. Predicted -0.5% (a), -0.4% (b), -0.1% (c) at equal model. Cost of a and b:
the mixer width grows from 8/16/16 to 16/24/32 lanes, 5-10% cycles, worth 0.4-0.8% by the planner's exchange rate. So a and b probably end near 0; c is the one that can win.
Adversarial: small files (more weights to learn), random_numbers.csv (nothing deterministic).

**2. Last byte and its run length per slot** for contexts 6 and 9 (11 in model 0). Hypothesis: a byte-wise view reaches a sure prediction after 2-3 repeats where eight bit
histories each need their own. Bound: the match model and the deterministic states already see most of it. Predicted -0.3% added to the set, about 0 instead of a context.
Cost: one more cache miss per context. Adversarial: data with alternating successors (counters.csv, JSON values).

**3. Final stage and selectors.** Map index: match length bucket and expected bit, or hashed order 2, instead of the expected byte; average in the logistic domain; weight set 2 by class
of the previous byte and match length instead of by the previous byte. The whole expected-byte map was worth 0.19-0.4% and set 2 0.49%, so a better index can win only a part of that: predicted
-0.05% to -0.1%, set 2 a loss. Costs nothing in time except order 2 (one more miss per bit). Adversarial: binary files without word classes (bash.bin).

## Results of W4

The tables up to "After the merge" were measured on C-0.7, before the speed side of W4 was known. **The last section decides.**

Screen: 8 files, model 1, equal model and threshold, extra cost ignored. The bold rows went on; the others stopped here.

| item | variant | change |
|---|---|--:|
| 1 | **(b) added input for states that saw one symbol** | -0.57% |
| 1 | (a) added input p - 1/2, scale 1/32 (1/16) | -0.11% (+0.87%) |
| 1 | (c) stretch(p) times n / (n + 1.5) instead of the plain input | +1.04% |
| 1 | **stretch(p) times 5/4 for those states, 0 for unseen ones, no new input** | -0.34% on top of set 2 |
| 2 | run predictor for context 6; 9; both | -0.36%; -0.18%; -0.53% |
| 2 | **one run predictor in place of the flag stage's opinion**, order 4 | -0.24% on top of items 1 and 3 |
| 2 | the same by order 3, 5, 6, words, line, string, column, word + last two bytes, against order 4 | 0.00, -0.05, +0.01, +0.10, -0.21 (model 2: +0.17), 0.00, +0.06, **-0.15** |
| 3 | map index: match length; order 2; order 1; misses | -0.11 to -0.25%; -0.04%; +0.08%; +0.06% |
| 3 | average in the logistic domain | +0.03% |
| 3 | set 2: class + match length; column; **two classes + match bucket** | -0.30%; +0.30%; -0.90% |
| 3 | set 2: third class, two groups | -0.14% on top |
| 3 | set 0: **quoted and class of the last byte** instead of the field state | -0.57% on top |
| 3 | set 1 without expectation, set 3 by run | -0.07% to -0.01% |

Train level 10, all 17 files, planner on, costs charged, each file decoded and compared; val measured afterwards in the same order.

| build | train | step | worst file, step 0 = start | val | step |
|---|--:|--:|---|--:|--:|
| start (C-0.7) | 4,091,162 | | | 5,753,475 | |
| + item 3, set 2 by two classes and match bucket | 4,065,639 | -0.62% | jq.patch +0.31% | 5,732,563 | -0.36% |
| + item 1, 5/4 and 0 | 4,057,052 | -0.21% | jq.patch +0.19% | 5,725,399 | -0.12% |
| + item 2, run predictor | 4,045,778 | -0.28% | openstack.log -0.05% | 5,713,457 | -0.21% |
| + item 3, third class | 4,039,645 | -0.15% | jq.patch -0.15% | 5,705,954 | -0.13% |
| + item 3, set 0 | 4,023,271 | -0.41% | jq.patch -0.31% | 5,688,745 | -0.30% |
| final cost of model 0 (1435 -> 1455) | **4,023,271** | 0 | jq.patch -0.31% | **5,691,091** | +0.04% |

In total train -1.66%, val -1.08%. On val hpc.log grows by 0.63%, all other files shrink. Level 11, train: 3,895,946 -> 3,813,892 (-2.11%) in equal time.
solid-train 4,389,527 -> 4,288,173 (-2.31%), solid-val 6,035,525 -> 5,967,181 (-1.13%).

**Plateau.** Four different changes on top of the final build, each kept out by the 0.1% rule on train:

| not kept | train | val |
|---|--:|--:|
| map index by match length, bit and class | -0.03% | -0.03% |
| second input for states that saw one symbol, mixer cost +5% (uncharged: -0.26% on train) | -0.08% | +0.10% |
| second layer selected by class of the last byte | -0.05% | -0.07% |
| average in the logistic domain | 0.00% | 0.00% |

This shows that these four are exhausted, not that the model is: items 1 to 3 were expected to give 0 to -0.3% together and gave -1.7%, almost all of it from
weight-set selectors nobody had varied before. Selectors are where a further wave should look. The +5% was an assumption; the slow test version of that input needed 13-20% more instructions.

- Predictions: item 1 (c), the favourite, was wrong by sign: young states deserve more weight, not less. "Set 2 a loss" was wrong too.
- Selecting the second layer by a value that stays the same for a whole nibble gave 0.15% but cost 4% cycles in model 1, gone once the bit number was added, and so was the gain: probably each bit then waits for the weight update of the bit before.
- Cost, decode cycles against the start, interleaved pairs, load 8-23: model 0 1.10 [1.06, 1.14], model 1 1.05 [1.01, 1.09], model 2 1.07 [1.06, 1.10], model 3 1.06 [1.04, 1.08].
  Charged: 1.08, 1.045, 1.08, 1.08.
- Adversarial, models 0 and 1: counters.csv -9.4%, -5.3%; random_numbers.csv -0.01%, -0.12%; bash.bin -0.63%, -0.68%; odd_quotes.txt -0.14%, -0.13%.

### After the merge with the fixed state maps (C-0.8, main 4b3357c)

Both sides changed what a bit history says to the mixer, so item 1 was measured again on top of the fixed maps. It is worth 0.07% there: **reverted**, by the same rule.
Items 2 and 3 stay (C-0.9). Final build against main, all files decoded and compared, planner costs charged:

| set | main 4b3357c | final | change | worst file |
|---|--:|--:|--:|---|
| train, level 10 | 4,075,020 | 4,018,030 | -1.40% | jq.patch +0.45% |
| val, level 10 | 5,739,768 | 5,683,843 | -0.97% | libuv.log +0.09% |
| solid-train, level 10 | 4,406,170 | 4,306,774 | -2.26% | |
| solid-val, level 10 | 6,034,631 | 5,986,301 | -0.80% | |
| train, level 11 | 3,884,981 | 3,816,601 | -1.76% | ci-fd.log -0.52% |

Against the start of W4 (C-0.7): train 4,091,162 -> 4,018,030 (-1.79%), val 5,753,475 -> 5,683,843 (-1.21%).

Plateau, on the final build, planner on; the first three leave the costs unchanged, item 1 too:

| not kept | train | val |
|---|--:|--:|
| item 1: 5/4 for states that saw one symbol, 0 for unseen ones | -0.07% | -0.00% |
| map index by match length, bit and class | -0.03% | -0.02% |
| second layer selected by class of the last byte | -0.04% | -0.06% |
| average in the logistic domain | +0.01% | +0.01% |

So four distinct changes in a row give less than 0.1% on train and on val. The second input per context was not repeated on this build (above: -0.08%, +0.10%).

- Cost against main, interleaved pairs, load 14-18: model 0 1.048 [1.036, 1.079], model 1 1.043 [1.021, 1.060], model 2 1.031 [1.003, 1.059], model 3 1.057 [1.018, 1.089].
  Charged: 1.081, 1.044, 1.080, 1.079, the ratios found before the merge. Left on the safe side because solid-train is close to the limit.
- Adversarial, models 0 and 1, main against final: counters.csv 7181 -> 4824, 4637 -> 4209; random_numbers.csv +0.00%, -0.08%; bash.bin -0.60%, -0.42%; odd_quotes.txt -0.23%, -0.18%.
- The synthetic vectors 2-5 of the specification grow by up to 0.8%: random printable text with copies, where classes and words mean nothing.

# W5: selectors and the merged codec (C-0.9), 2026-12-23

Start 5519d63, train level 10 4,018,030, val 5,683,843. Written before the first run. Screen: 8 files of `scratch/f/mix` at equal model; survivors on all of train
with cost charged, then val once per kept step. Keep rule as in W4, "no file worse than +0.5%" against main.

**1. Fixed state maps again.** Leave-one-out over contexts 0, 1, 2, 6, 7 and the others one by one, with and without the 5/4 rule. Hypothesis: the new selectors
moved the optimum. Bound: fixed against adaptive for all five was 0.0 to 0.4% at equal model. Predicted -0.05%. A larger fixed set also saves time. Adversarial: files whose
statistics are far from the fixed table (counters.csv, bash.bin).

**2. Selectors.** (a) set 1 when the byte is not expected any more (now one row): class or state of the failed match. Predicted -0.05%. (b) set 3: field state and number of
known contexts, now also with quote or in-word state. Predicted -0.1%. (c) flag weights FW: match length bucket and classes; quote state or misses added. Predicted -0.1%, bounded by the
0.26% that the byte classes were worth there. (d) match-bit predictor: sharper index with the class of the expected byte. Predicted -0.1%. (e) learning rate per set: predicted
-0.1%, sets with many rows want a higher rate. (f) a fifth set: predicted -0.3% at equal model for 3-5% more cycles, so about 0. Adversarial: small files, which cannot fill more rows.

## Results of W5

Steps in keep order, level 10, planner on, costs charged, all files decoded and compared. "Main" is C-0.8 (4b3357c and 61f39c9 have the same codec).

| build | train | step | worst file against main | val | step |
|---|--:|--:|---|--:|--:|
| main | 4,075,020 | | | 5,739,768 | |
| start, W4 on top of main, new costs | 4,016,304 | | jq.patch +0.42% | 5,679,493 | |
| 1. learning rate 14 for all four sets, no decay, no count of mixed bytes | 4,007,821 | -0.21% | jq.patch +0.18% | 5,669,209 | -0.18% |
| 2. flag weights also by column (8 buckets) | 4,000,648 | -0.18% | jq.patch +0.39% | 5,661,323 | -0.14% |
| 3. set 3 also by run predictor against expected byte | **3,995,763** | -0.12% | jq.patch +0.32% | **5,656,368** | -0.09% |

Final against main: train -1.94%, val -1.45% (no val file grows, libuv.log -0.36% is the smallest gain), solid-train 4,406,170 -> 4,275,160 (-2.97%),
solid-val 6,034,631 -> 5,947,221 (-1.45%), train level 11 3,884,981 -> 3,799,272 (-2.21%).

**Stopped by the plateau rule**, not by the cap: after step 3 four distinct tries in a row gave less than 0.1% on train and on val.

| not kept, on top of the final build | train | val |
|---|--:|--:|
| set 1 by run predictor against expected byte | -0.04% | -0.05% |
| match-bit predictor also by class of the expected byte | -0.04% | -0.03% |
| fifth weight set, by exact column, 5% more cycles charged (measured 6-8%; uncharged -0.18%, -0.12%) | +0.01% | +0.09% |
| set 1 by column bucket and class where the byte is not expected | -0.06% | -0.04% |

- Set 1 by run agreement was tried first as step 3 and missed the rule by 83 bytes (-0.098% train, -0.10% val). Set 3 with the same signal passed and took its place.
  So one more val run was made than there are kept steps.
- Fixed state maps, final rules, model 1, threshold 235, 17 train files: none fixed +0.20%; without context 0, 1, 6: +0.03, +0.04, +0.04%; with 10 or 12 as well: -0.01, +0.01%. Context 7
  (8 files, model 2, start of W5): +0.02% without. Context 2 is only in models 0 and 3; adaptive it gives model 0 0.11% (8 files), too little for a model the planner seldom picks. H's set stays.
- The 5/4 and 0 rule of W4 item 1: -0.03% with the planner after step 2, -0.06% at equal model on the final rules. Still out.
- Screen on 8 files, model 1, at equal model: set 1 (7 variants) 0.00 to -0.08%; set 3 (9) 0.00 to -0.08%; match-bit index (7) +0.16 to +0.01%; run-bit index (4) 0.00 to -0.02%;
  flag weights (18) 0.00 to -0.24%; rate of set 0, 1, 2, 3 at 10 instead of 7: -0.08, -0.01, -0.09, -0.02%; second layer's rate 1, 3, 4: +0.05, -0.01, +0.01%; fifth set (10) +0.04 to -0.10%.
- Predictions: the rate was right in sign and twice as strong as predicted; "sets with many rows want more" is true but 14 for all is as good. A constant rate is best on the 80 MB file too (train.solid -0.19%), where
  the old decay had long ended.
- Costs, interleaved with main: models 0-3 1.057, 1.054, 1.044, 1.021 (27-48 pairs, load 16-18), for a build with set 1 instead of set 3; the final build gave 1.060, 1.043, 1.018, 1.040 (17-29 pairs).
  Charged is the first row: 1379, 1590, 1989, 2481.
- Adversarial, models 0 and 1, main against final: counters.csv 7181 -> 4579, 4637 -> 4037; random_numbers.csv +0.02%, -0.07%; bash.bin -0.97%, -0.81%; odd_quotes.txt -0.20%, -0.15%.
- 85 minutes of the 120 used.
