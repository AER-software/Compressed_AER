# STATUS

Goal: section 0 of AER_COMPRESSION.md. Codec frozen at tag `rc1`; nothing in src, include, reference, tests or Makefile has changed since.

**Engineering: COMPLETE**, with the exceptions listed below. **Evidence**: one sealed run, one machine, loaded timings, one model family. **Benchmark: TARGET MET**, -23.6% (DECISION.md).

## Gates, checked against the brief on 2026-12-24

| Gate | Requirement | Evidence |
|---|---|---|
| G0 | capabilities, assignments | bench/PLATFORM.md, tasks.csv, DECISIONS.md |
| | corpus, rules, references, format draft | manifests/, bench/corpus_*.sh, bench/PROTOCOL.md, bench/results/, FORMAT.md, lab/ (S0) |
| G1 | pack, list, test, unpack; raw, RLE, LZ; truncation, bad offset, output limit | tag `g1`; `make test` (tests/frame.c, tests/lz, tests/cli.sh) |
| G2 | independent decoder, vectors, inverse arguments, sanitizers, other architecture | reference/, tests/conformance: `make test-reference`, 1870 checks, 0 failures; proofs/; `make sanitize`; x86_64 through Rosetta only |
| G3 | sections 2-5: survey, predictions, interactions | references.csv, bench/SURVEY.md, bench/INTERACTIONS.md, FORMAT.md, include/aer.h |
| | two entropy backends, own candidate, ablations | research/entropy/BACKENDS.md, ABLATION.md; research/structure/RESULTS.md |
| | section 8: S0-S6, evidence table, vectors, resources, stress, drift | research/space/: DECISION.md, flight-evidence.md, spacecraft-experiments.csv; `make -C research/space check` |
| G4 | three optimization families, caps, plateau rule, freeze | experiments.csv, research/entropy/waves.csv, research/perf/NOTES.md, DECISIONS.md |
| G5 | clean rebuild by an independent worker, sealed split once | audit/FINAL.md, bench/results/raw/holdout |
| G6 | build, examples, plots, licences, memo, release checks on the artifact | README.md, examples/api.c, bench/plots, LICENCES.md, DECISION.md; fresh clone of main: all suites pass |

An earlier version of this file marked G3 passed while parts of section 8.3 and the S5 drift test were missing, and some tools were Python although section 1 asks for C17.
Both were fixed on 2026-12-24. The port also showed that the ablation table described a codec older than rc1; it was measured again.

## Exceptions, none hidden in a "pass"
- **OpenZL is unmeasured**: its build was refused by the permission check. It is listed as excluded in references.csv. RAR is excluded for its licence.
- **CCSDS 123 vectors** need a login: no conformance statement.
- Decode CPU: within the limit in the medians, over it on a heavily loaded machine (bench/PROTOCOL.md, addendum).
- Shell scripts drive the tests and benchmarks; the logic and measurements are C17.
- The holdout is used. Any change of the codec needs a new one.

## Resume
Next experiment: "Most promising next experiment" in DECISION.md. Command: `make release test test-reference`.
