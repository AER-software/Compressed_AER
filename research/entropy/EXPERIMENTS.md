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

Costs were measured on a loaded machine (load 11-33), as ratios of interleaved pairs of runs, 56-70 pairs for models 1 and 2 (`scratch/f/w3/pr.py`): 0.959 [0.948, 0.988]
and 0.973 [0.961, 1.001] against the start; models 0 and 3 medians of 7 and 5 runs, 0.956 and 0.924. The constants were scaled by these, model 3 only by 0.96.
