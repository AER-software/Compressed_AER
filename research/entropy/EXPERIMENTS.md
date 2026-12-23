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
