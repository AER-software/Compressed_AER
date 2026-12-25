# STATUS

## Do not store data with `rc2-candidate3` or `rc2-candidate4`

Both can lose or lock data at level 10, the default. Found by the audit of candidate 4 (audit/RC2-candidate4.md), fixed in `rc2-candidate5`; RC1 (`rc1`, `main`) does not have this code.

* D1: above 64 MiB of input, the content after the first 64 MiB can be lost. `unpack` reports it (CHECKSUM), but too late. `pack -o` decodes its result before publishing it and would fail instead; `pack` to standard output and `aer_encode` report success. Shown with forced block choices, never yet through the plain command line.
* D2: a frame packed from a pipe can need more memory than `unpack` allows by default (MEMORY_LIMIT). The data is intact; a higher `-M` gives it back.

## Do not pack with `rc2-candidate5` (or 3 and 4): `pack` can crash

Found on 2026-12-25 after the audit, by a new test; the audit missed it. With more than five threads, level 10 (the default) crashes (stack overflow in the suffix sorter) on content that repeats a long incompressible part, for example 90 KB of noise repeated to 3 MB.
Any level that uses BWT blocks could meet it. No archive is written and the input is not touched; archives that were written are not affected. `-T 5` or fewer avoids it. Fixed in `rc2-candidate6` (src/bwt/sort.c, tests/sort.c, R46); the auditor of candidate 6 reproduced the crash in candidate 5 and not in candidate 6.

## RC2 (2026-12-25, tag `rc2-candidate6`): GOAL NOT MET, documented as unresolved

Goal: files smaller than LZMA2 and faster than Deflate-6 both ways, at the same time, keeping RC1's lead on developer data. Independent verdicts: audit/RC2-candidate6.md. Numbers: bench/results/rc2.md.
The sealed set holdout4 was opened once, by the auditor, after the tag.

| | Criterion | Result |
|---|---|---|
| C1 | level 12 smaller than LZMA2 | met: -2.81% on general, **-0.96% on the sealed set**. Smaller on 13 of 28 files; in random draws of such files it wins 75% of the time |
| C2 | level 12 encodes faster than gzip -6 | **missed**: on general 4.8% faster (not separable by the 10% rule), on the sealed set 10.5% slower (an unplanned repeat: 7.6%). Ten threads against one; on one thread 3.7 and 5.0 times the CPU |
| C3 | level 12 decodes faster than gzip -6 | **missed**: 1.79 and 1.61 times the wall time; 7.7 and 5.7 times the CPU |
| C4 | level 10 at least 23.6% below xz on developer data | met by 0.02 points: 23.62%, and val equal to RC1. Not by level 12, which is 13.9% larger than xz there |
| C5 | level 10 decodes general within 36.0 s of CPU | met: 23.2 s |
| C6 | exactness | met within the tests: no crash, hang, quadratic time or wrong content found |
| C7 | memory | decode at most 192 MiB; encode up to 1.6 GiB at level 12 and 2.5 GiB at level 10 |
| C8 | OpenZL and libaec | measured. Trained OpenZL halves our size on sao and wins on the radar file |

The tuning after candidate 5 (R42 to R50) took about a quarter off the encoding time (10.69 to 8.19 s on general, own runs in one session) and little off decoding. My own runs had shown encoding 4% faster than gzip -6 on holdout3 as well; that set had been used for tuning, and the lead did not carry over to unseen files.

Known and left: `optimal` in src/lza/parse.c sets a path price of 2^31 or more to 0. A block of 1 MiB that hardly shrinks could reach it; the output stays valid and could be a little larger (found by reading, not measured).

How far C3 is: on one thread level 12 decodes general in 3.3 to 3.5 s of CPU (audits of candidates 5 and 6), most of it in BWT blocks. Ten cores of this machine are worth about eight fast ones, so perfect use of them would take 0.41 to 0.44 s, at most 13% less than gzip -6, with nothing left for reading, checksum and writing, which are serial.
C3 therefore needs cheaper blocks, not only better scheduling. LZA blocks alone are fast enough (0.39 s, R41) but 3.6% larger than LZMA2 even with the slow parser, which encodes four times slower than gzip -6. This is an argument about this design on this machine, not a proof for others.

Three ways to make LZA blocks denser without more work for the decoder were measured in the encoder and failed (thirteen largest files of general, 77,038,473 bytes as LZA blocks; LZMA2 needs 4% less on the corpus): blocks that inherit the models of an earlier block -0.5% (R51), more context for literals -0.02% (R52),
distances counted by the byte before them 0.0% (R53). What they showed: on text 70 to 80% of an LZA block are distances, which a BWT block does not have and pays for with decoding time. No tested idea is left that would close C3 together with C1 and C2.

## Candidate 5 (2026-12-25, tag `rc2-candidate5`), superseded

Goal: files smaller than LZMA2 and faster than Deflate-6 both ways, at the same time, keeping RC1's lead on developer data. Independent verdicts: audit/RC2-candidate5.md. Numbers: bench/results/rc2.md.

| | Criterion | Result |
|---|---|---|
| C1 | level 12 smaller than LZMA2 | met: -2.8% on general, **-0.32% on the sealed set**. Narrow: smaller on 13 of 29 files, and without one file (minilm.safetensors) the total would be larger |
| C2 | level 12 encodes faster than gzip -6 | **missed**: 25% slower on general, 34% on the sealed set, with ten threads against one; 3.9 and 4.8 times the CPU |
| C3 | level 12 decodes faster than gzip -6 | **missed**: 1.9 and 1.6 times the wall time; 7.6 and 5.4 times the CPU |
| C4 | level 10 at least 23.6% below xz on developer data | met: 23.62%, and val equal to RC1. Not by level 12 (+12.8%) |
| C5 | level 10 decodes general within 36.0 s of CPU | met: 23.6 s at load 2 to 5 |
| C6 | exactness | met within the tests; the auditor found no new defect |
| C7 | memory | decode at most 193 MiB; encode up to 1.7 GiB |
| C8 | OpenZL and libaec | measured. OpenZL halves our size on data whose layout it knows |

What RC2 did reach: level 10 is the smallest of the 15 codec settings measured on the sealed mixed set (78,851,328 bytes, 10.4% below LZMA2). Level 12 decodes faster than that of candidate 3 and is smaller.

Why the three goals do not meet (R41, general corpus, calm machine, developer's runs). Below 1 is faster than gzip -6:

| variant | size against LZMA2 | encode, gzip -6 = 1 | decode, gzip -6 = 1 |
|---|--:|--:|--:|
| level 12 | -2.8% | 1.3 | 1.8 |
| LZA blocks only, slow parser | +3.6% | 4.0 | 0.85 |
| the same, BWT blocks where they cost least | 0.0% | not measured | 1.11 (computed) |

The last row picks files with knowledge of the results, so a real rule would do worse.

**Open**, both needed: a parser more than four times faster at the density of the slow one; and either a decoder of BWT blocks that takes 22% less time to draw level with gzip -6, or 43% less to beat it by the 10% that counts as separable, or an LZ format 3.5% denser at the same decoding speed. Nothing here proves that the goal is impossible. holdout3 and holdout4 are used up; a next candidate needs a new sealed set.

Check: `git checkout rc2-candidate6 && make release test test-reference test-math`; `make sanitize`. Candidate 3 is judged in audit/RC2.md.

---

## RC1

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
- libaec was not built for RC1; RC2 measured it (R19).
- Restore time and time to first byte were not fully repeated on rc1 (bench/OPERATIONS.md). Level 1 was compared with lz4 and zstd by CPU time, not in a live stream.
- OpenZL was unmeasured for RC1; RC2 built and measured it (R19). RAR is excluded for its licence.
- **CCSDS 123 vectors** need a login: no conformance statement.
- Decode CPU: within the limit in the medians, over it on a heavily loaded machine (bench/PROTOCOL.md, addendum).
- Shell scripts drive the tests and benchmarks; the logic and measurements are C17.
- The holdout is used. Any change of the codec needs a new one.

## Resume
Next experiment: "Most promising next experiment" in DECISION.md. Command: `make release test test-reference`.
