# STATUS

Goal: section 0 of AER_COMPRESSION.md. Codec frozen at tag `rc1`; nothing in src, include, reference, tests or Makefile has changed since.

**Engineering: INCOMPLETE. This is the final checkpoint of the run.** G3 and the ledger rule of section 7 fail for one reason that cannot be repaired: many experiments
have no prediction written down beforehand (Exceptions, first item). That is the ruling of the independent reviewer (audit/GATES.md, "Second pass"). The codec itself passes G1 and G2.
 **Evidence**: one sealed run, one machine, loaded timings, one model family. **Benchmark: TARGET MET**, -23.6% (DECISION.md).

## Gates, checked against the brief on 2026-12-24

| Gate | Requirement | Evidence |
|---|---|---|
| G0 | capabilities, assignments | bench/PLATFORM.md, tasks.csv, DECISIONS.md |
| | corpus, rules, references, format draft | manifests/, bench/corpus_*.sh, bench/PROTOCOL.md, bench/results/, FORMAT.md, lab/ (S0) |
| G1 | pack, list, test, unpack; raw, RLE, LZ; truncation, bad offset, output limit | tag `g1`; `make test` (tests/frame.c, tests/lz, tests/cli.sh) |
| G2 | independent decoder, vectors, inverse arguments, sanitizers, other architecture | reference/, tests/conformance: `make test-reference`, 1870 checks, 0 failures; proofs/; `make sanitize`; x86_64 through Rosetta only |
| G3 | sections 2-5: survey, predictions, interactions | references.csv, bench/SURVEY.md, bench/INTERACTIONS.md, FORMAT.md, include/aer.h |
| | two entropy backends, own candidate, ablations | research/entropy/BACKENDS.md, ABLATION.md; research/structure/RESULTS.md |
| | sections 1, 3, 4, 6: source model, regret, oracle, suffix candidates, general and small files, scaling, decoder size | research/accounting/README.md, bench/results/general.md, small-val.md |
| | section 8: S0-S6, evidence table, vectors, resources, stress, drift | research/space/: DECISION.md, flight-evidence.md, spacecraft-experiments.csv; `make -C research/space check` |
| G4 | three optimization families, caps, plateau rule, freeze | experiments.csv, research/entropy/waves.csv, research/perf/NOTES.md, DECISIONS.md |
| G5 | clean rebuild by an independent worker, sealed split once | audit/FINAL.md, bench/results/raw/holdout |
| G6 | build, examples, plots, licences, memo, release checks on the artifact | README.md, examples/api.c, bench/plots, LICENCES.md, DECISION.md; fresh clone of main: all suites pass |

The gate table was wrong twice on 2026-12-24. First it passed G3 without the missing parts of section 8.3 and S5; then the independent gate review (audit/GATES.md) found parts of
sections 1, 3, 4 and 6 missing and undeclared. All of them were measured afterwards. The second pass found the planner regret wrong and three comparisons missing; these are corrected in 696d35d and have not been reviewed again. The Python tools were replaced by C17, and the ablation table, which described a codec older than rc1, was measured again.

## Commands per gate

Run on a fresh clone from GitHub at revision 696d35d, 2026-12-24. Later commits change documents only.

| Gate | Verdict | Command | Exit | Result |
|---|---|---|--:|---|
| G0 | pass with exceptions | `make bench-smoke` | 0 | references run |
| G1 | pass | `make release`; `make test` | 0; 0 | |
| | | the pack, test, list, unpack, cmp sequence of section 0.4 | 0 | identical file |
| G2 | pass with exceptions | `make test-reference` | 0 | 1870 checks, 0 failures |
| | | `make test-math`; `make sanitize` | 0; 0 | |
| G3 | **FAIL** | `make -C research/space check` | 0 | the tools pass; the missing predictions fail the gate |
| | | `bash bench/oracle.sh bench/results/raw/holdout/files` | 0 | table in research/accounting/README.md |
| G4 | pass with exceptions | `git diff --exit-code rc1 HEAD -- src include reference tests Makefile FORMAT.md` | 0 | codec still frozen |
| G5 | pass with exceptions | `cc -O2 bench/agg.c -o agg && ./agg -b xz-lc4-d64m -c aerc-10 bench/results/raw/holdout/files/*.csv` | 0 | -23.6% [-34.4, -16.8], 17 of 17 files smaller. Recomputes the committed rows; the sealed run is in audit/FINAL.md |
| G6 | pass with exceptions | `cc -std=c17 -Iinclude examples/api.c build/libaer.a -o build/api && build/api < README.md` | 0 | |

## Exceptions
- **Predictions not recorded in advance**: 26 of 65 rows of experiments.csv and 69 of 73 of spacecraft-experiments.csv. The brief requires them; this cannot be repaired.
- **General files**: level 10 takes 257% of the decode limit there. The archive claim holds for developer data only.
- G4: an LZ block type for concatenated input is bounded (about 1%), not tested.
- The spectral test set of the CCSDS report is behind the same login as the vectors; CRISM cubes were used instead.
- **No repository licence**: the owner has to choose one.
- libaec, a public implementation of CCSDS 121, was not built or compared. It is third-party code and needs the same approval as OpenZL.
- Restore time and time to first byte were not fully repeated on rc1 (bench/OPERATIONS.md). Level 1 was compared with lz4 and zstd by CPU time, not in a live stream.
- **OpenZL is unmeasured**: its build was refused by the permission check. It is listed as excluded in references.csv. RAR is excluded for its licence.
- **CCSDS 123 vectors** need a login: no conformance statement.
- Decode CPU: within the limit in the medians, over it on a heavily loaded machine (bench/PROTOCOL.md, addendum).
- Shell scripts drive the tests and benchmarks; the logic and measurements are C17.
- The holdout is used. Any change of the codec needs a new one.

## Resume
Next experiment: "Most promising next experiment" in DECISION.md. Command: `make release test test-reference`.
