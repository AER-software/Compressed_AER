# aer Compression
## 0. Claude’s operating brief for Diri

Use the project name **compressed-aer**, the CLI name **aerc** and the provisional extension **.aer**. The first release is experimental. Preserve the existing repository's naming if already established. Read this entire document on the first turn and after any reset that loses the acceptance criteria. This file is the engineering brief. The text below starts the run in a fresh Claude Code session.

```text
/goal Read AER_COMPRESSION.md in full. Be the lead orchestrator in Diri. Use the highest available reasoning effort and maximum useful parallelism within my existing permissions and subscriptions. Launch real specialist sessions now, escalate hard problems to stronger available agents, and independently verify their work. Build, run and optimize the standalone C17 lossless codec, including the rover research track. Deliver the first working archive before open-ended research, then complete every feasible gate in section 0. Keep STATUS.md current across resets. Finish only with reproducible results and an independent audit, or a clearly marked incomplete checkpoint if no authorized work remains. A benchmark win is a target, never a condition for stopping.
```

### 0.1 Own the outcome

Act as chief compression researcher, lead C systems engineer and integration owner. Use the strongest reasoning available to you for decisions that affect many modules. Actively delegate. The output must include an original runnable lossless compressor and decompressor, with an independent evaluation of what they achieve. Planning, surveys, mock implementations, wrappers, benchmarks without round trips and a green task board are insufficient.

Treat the aer design goal as a measurable tradeoff. Reduce the full number of bytes stored on disk while respecting decode latency, CPU, peak memory and implementation size. The archive profile takes priority. Developer workloads, including streams from aer Terminal, aer AI and aer Remote, are the main use case. Keep arbitrary byte input supported. Treat any experimental integration with those projects as a future client of this library. Work exclusively in this dedicated checkout and its own temporary worktrees. Never touch another Diri project's files, sessions, permissions, quotas or background tasks.

### 0.2 Preflight and delegation

1. Inspect local project instructions, current paths, working tree, existing milestones, available compilers, memory, free space and authorized models and tools. Record the base revision, platform, constraints, and capabilities without dumping environment variables or credentials. If this is an empty new project outside any Git repository, establish a local repository and baseline from these project files if permitted. Never initialize over another repository, stage unrelated files or discard changes. When commits are unavailable use assigned nonoverlapping paths and patch files.
2. Use Diri's live MCP tool schemas. Confirm parent identity through `diri_whoami` and inspect this run's children through `diri_list_children` if exposed. Reuse matching active workers on resume. Check actual availability before selecting a model. Use the most capable authorized Claude reasoning model for math, architecture and contested tradeoffs. Prefer a strong dedicated coding agent such as Codex for C optimization, independent implementation or audit when available. Choose by demonstrated task quality. Do not invent model IDs, change billing or enable paid overages. Request the highest supported reasoning setting on hard tasks when the real interface permits it. Report the actual model and effort if known, otherwise say unknown.
3. For each writing worker, prepare a real isolated branch and Git worktree from a named clean project checkpoint. Check the starting HEAD, working directory and file ownership. Supply the verified absolute worktree path as `cwd`. Do not trust an automatic worktree flag. Include the relevant version of this spec and agreed interfaces in each checkout. If worktrees are impossible, enforce disjoint paths. The lead alone owns shared API headers, build entry points, format versions, task ledger, final merges and release status.
4. Start independent tasks together with `diri_open_sessions` or `diri_open_session`. Use `diri_tag_agent` for focused consultations. Use `diri_send_message` to clarify requirements, `diri_wait_for_session` to collect the next completed turn, and `diri_read_session` to verify its result when necessary. Ask workers to use `diri_report_to_parent` where supported. Check session identities and outputs. A finished turn alone does not close a task. If the installed version differs, follow the tools actually exposed. References: [Diri MCP](https://diri.sh/docs/mcp/), [tool catalog](https://diri.sh/docs/mcp-tools/), [Claude Code goals](https://code.claude.com/docs/en/goal).
5. If Diri delegation is absent, use authorized native Claude subagents with equivalent assignments. If neither mechanism works, record the precise limitation, continue with sequential role passes and explicitly label the lack of independent review. Do not fabricate agent activity or claim an independent audit by re-reading your own work. Do not wait on a worker when the lead has an unblocked task.
6. Start as many of the first assignments as can run productively now. Expand to additional agents as soon as the interfaces are settled. Keep the queue moving, reuse specialists, avoid duplicate work and do not spawn recursive teams. Only the lead dispatches workers. Parallelize research, proof, implementation and correctness work. Reserve an exclusive quiet benchmark window for final timing, pausing heavy work from this project only. If other workloads interfere, record the interference and defer precise speed claims.
7. Use existing permissions. Do not purchase services, modify global security settings, upload private corpora, publish releases, deploy software or push remotes. Inspect external code before execution. Use temporary, bounded workspaces for samples and tests. Do not fill the user's disk, exhaust RAM or continue a runaway test. Keep working locally if external data or another model is unavailable.

### 0.3 Assignment board

Use the following as work packages. One person or session may take several in sequence. Never delay the first codec while waiting for the full survey.

| ID | Owner and initial task | Paths and required evidence |
|---|---|---|
| A | Strongest mathematical reasoner. Derive invertibility and exact expansion bounds for the draft grammar. Challenge hidden state in parsing and selection. | proofs/ and small independent checks in tests/math/. Deliver a counterexample to at least one invalid simplifying assumption. |
| B | Benchmark engineer. Reproduce the supplied lab, prepare corpus splits and measure reference compressors. | bench/ and manifests/. Provide exact commands, negative results, pass/fail records, raw measurements and a resource ledger. |
| C | Scalar codec engineer. Implement raw, run and LZ blocks using the agreed interfaces. | src/lz/ and tests/lz/. Supply overlapping match vectors and an exact tiny-input comparison. |
| D | Independent decoder engineer. Read the spec and vectors only until the first implementation is frozen. | reference/ and tests/conformance/. No shared production parser, bit reader or decoding logic. Test both directions against valid and invalid frames. |
| E | Spacecraft specialist. Build the mission evidence table and reversible adaptive Rice controls, then sections 8.2–8.4. | research/space/. Deliver validated vectors, per-family comparisons and transfer tests on developer data. |
| F | Entropy specialist. Derive and implement two competing bitstream backends. | src/entropy/ and tests/entropy/. Report actual bits, normalization, model overhead, final states, corner cases and decoder bounds. |
| G | Structure and history specialist. Study changes between repository snapshots and interleaved developer logs. | research/structure/. Provide one new reversible proposal and ablations with all model and metadata costs. |
| H | Performance specialist. Profile validated scalar code, estimate bounds and test isolated hot-loop improvements. | research/perf/ plus explicitly assigned implementation files. Give reproducible profiles, compiler flags and scalar equivalence results. |
| I | Independent release reviewer. Use another high-capability session with no authorship of the candidate. | audit/. Rebuild from clean sources, challenge format, math and evaluation, reproduce the headline table and report unresolved issues. |

On the first turn dispatch A, B and E while you freeze the smallest viable frame spec, the API, build scaffolding, error contract and test-vector conventions. Dispatch C and D against the same numbered contract as soon as it exists. Add F and G when their inputs are ready. Start H after profiling is meaningful. Reserve I for independent review, with an earlier review at the first correct milestone if feasible. With fewer slots multiplex the assignments by dependency. Keep the lead actively implementing framing, integration and CLI behavior.

**Worker ticket template.** Supply the actual values for every field. Tell each worker to remain in its checkout, use C17, avoid launching other agents, preserve unrelated work and report back when complete or blocked.

```text
ID / role / target revision / working directory / owned paths
Question to answer and reason this affects the current milestone
Allowed inputs and exact resource budget / prohibited data
Interface version / required invariants / acceptance tests / stop condition
Return the patch or commit ID, changed files, commands actually run, test exit codes,
measured bytes and resource use where relevant, assumptions, failures and next action.
```

**Escalation policy.** Give the hardest tasks to the strongest model at the outset. Escalate immediately for disputed proofs, decoder disagreement, undefined behavior, hardware-specific mismatches, irreproducible gains and benchmark leakage. Escalate routine tasks after two distinct failed approaches or one repeated failure without new evidence. Send the smallest reproducer, invariant, expected and actual output, attempted fixes and current diff. Ask a stronger authorized specialist to solve it independently. If already at the top tier, request a second independent approach, preferably from another model family. Settle disagreements by derivation, minimized counterexample or reproducible tests. Do not average guesses. Maintain single-writer ownership during escalation. If the second approach also stalls, isolate the failed branch, preserve evidence and return to the last correct implementation.

### 0.4 Milestones and acceptance

Maintain a single human-readable STATUS.md and a compact tasks.csv with owner, session handle, branch, revision, dependency, state, evidence path and next action. Use queued, active, review, verified, failed or blocked. Log decisions in DECISIONS.md. After each merge or experiment update the last green revision, the smallest reproducible failing case and the next executable command where applicable. When recovering from interruption, reconcile actual files, revisions, processes and live children before launching replacements. Preserve negative results and avoid repeating completed jobs. Give concise milestone reports with counts, measured results, confidence limits, unresolved questions and next action. Estimate time only from observed throughput on comparable tasks, with uncertainty. Never count partial work as complete.

| Gate | Exit evidence |
|---|---|
| G0 — Control | Local capabilities recorded. Actual worker assignments recorded. A reproducible development corpus, benchmark rules, preliminary reference measurements and an explicit format draft exist. If the optional lab is missing, construct S0 from section 8 and document any differences. If a dependency is unavailable, complete the independent work first. |
| G1 — First useful release | A clean C17 build produces a standalone CLI that packs, lists, tests and unpacks real files. Implement raw fallback, RLE and at least one actual LZ match mode. Show a byte-exact round trip on empty, binary, repetitive, random, source and log data. Demonstrate net compression on at least one nontrivial repeated input. Demonstrate a detected truncation, a rejected invalid offset and a predeclared output limit. Save this working version before expanding scope. |
| G2 — Trust | An independently written decoder, deterministic portable vectors, documented inverse arguments, bounded streaming, differential tests and sanitizer runs support the same frozen format. Test archives on available architectures. Fix every reproducible correctness failure in accepted paths or disable the failing feature. Record untested targets honestly. |
| G3 — Research | Complete sections 2–5 and 8 with a hypothesis ledger, two independent entropy backend candidates, the original research candidate, controlled ablations and a comparison against resource-matched competitors. Discarding an experiment is valid when the evidence explains why. Model all required decoder state. |
| G4 — Optimization | Apply section 7 on validation data. Log at least three genuinely distinct optimization families and their effect. Define a finite queue of residual hypotheses and explicit per-experiment compute caps before each wave. A new wave needs measured headroom. Once the plateau rule holds or all remaining items have documented bounds below the threshold, freeze a candidate and the evaluation protocol. |
| G5 — Evaluation | An independent worker reproduces results from a clean checkout. Use the sealed split once per frozen candidate family, with one preselected primary candidate. Repeat timings only as preregistered. Record unsupported equipment, missing datasets and unevaluated references. No tuning on released answers. |
| G6 — Handoff | Provide the build, usage examples, tests, decoder, clean rebuild commands, specifications, references, evidence and final decision. Re-run the release checks against the exact artifact delivered. Record the champion under each tested resource class and the most important regression. |

Provide these reproducible entry points in a Makefile or document exact equivalents for the existing build system. Use C17 executables for new test runners and benchmark logic. Keep build rules declarative. Avoid requiring Python, Rust, C++, a server, third-party codecs or a network connection for the standalone release build.

```sh
make release
make test
make test-reference
make sanitize
make bench-smoke
./build/aerc pack -o build/demo.aer README.md
./build/aerc test build/demo.aer
./build/aerc list build/demo.aer
./build/aerc unpack -o build/recovered.md build/demo.aer
cmp README.md build/recovered.md
```

Use a new empty scratch folder for outputs on every demonstration. Run CLI failures in tests and ensure existing destination files remain untouched. Validate input, output and truncation limits in the API as well as the CLI. In stream mode document that already emitted output may be unverified until the trailer succeeds.

### 0.5 Research agenda for aer

**One high-value experiment.** Take consecutive snapshots of a project with an inserted function, edited identifiers, moved code and rewritten build logs. Compare a solid LZ stream, independently compressed versions and a reversible two-stage alternative. Select anchor matches from already reconstructed history using content-defined boundaries, then represent unmatched spans as exact literals, matches or aligned byte residuals. Record every anchor, escape, reference distance and model reset. Count the initial snapshot and bound memory. Reject circular or future references. Test on a hostile case with random edits that destroy nearly all anchors. Compare against a stronger long-window LZ baseline using the same CPU and memory. Never call this novel solely because the variant was designed here.

**Operational metric.** For aer Remote, report end-to-end cold restoration time for a snapshot using measured decode time and a clearly labeled transfer model. With serial execution, a denser format B beats A when (bytes_A − bytes_B) / bandwidth > decode_B − decode_A, provided all other costs match. Keep bytes and bytes/s consistent. Separate overlapping decode and transfer from the serial model. Measure random access overhead and time to first useful file. Keep this supplementary to the primary archive objective.

**Prevent false progress.** Before each iteration require a named bottleneck, a best-case estimate, an adversarial case and a go/no-go rule. Reject unprofitable changes when the data supports doing so. Preserve the smallest validated archive per budget and the fastest non-dominated alternative. Deduplicate equivalent experiments across workers. Never silently trade away decoder memory, compatibility, integrity, or generality. For experimental changes that lose the benchmark, retain the evidence without shipping unnecessary complexity.

### 0.6 Final verdict

Use three separate outcomes: engineering readiness, strength of evidence and performance against the 3% stretch target. A correct, reproducible codec that loses to a competitor can complete the research. A size win with a broken decoder fails. Support every green gate with a file path, exact command, exit result and revision. If a required dependency is truly unavailable, enumerate it and continue all unaffected gates. Finish as **INCOMPLETE** if a required gate remains blocked after exhausting authorized alternatives. Never downgrade a requirement or fabricate an equivalent pass. Otherwise report **COMPLETE** and separately **TARGET MET**, **TARGET MISSED** or **INSUFFICIENT EVIDENCE**. No release publication is requested.

At handoff show the best qualifying rival, aer's bytes versus that rival, relative savings, encode and decode MiB/s, peak RAM, test counts, anomalies and one reproducible command to verify the result. List any outstanding external approvals in a single concise group. Stop workers belonging to this run cleanly when their results have been collected. Preserve their patches and evidence.

## 1. Success contract

You are responsible for compression research, C17 systems implementation, correctness and independent measurement. Operate in the checkout, preserve existing work and use a scratch directory for generated files. Continue beyond a plan. At the end of each experiment update STATUS.md with revision, pending hypotheses, commands, measurements, blockers and next action.

1. For every supported finite byte string x, including empty input, require decode(encode(x)) = x. Verify exact bytes, lengths and ordering, including embedded zeros, invalid UTF-8, unusual line endings, duplicate keys and arbitrary binary. No normalization. A hash alone is insufficient.
2. Minimize total stored bytes. Include headers, flags, model weights, dictionary, indexes, checkpoints, transforms, entropy tables, final states, checksum and padding. No training on evaluation data, hidden cache, network, per-file external state, benchmark-specific hardcoding or reconstruction by filename. A decoder plus the archive must suffice under the self-contained contract.
3. Build two distinct entries. The reference ensemble may call external compressors to estimate headroom. The independent entry must implement its own reversible transforms, parsing, probability models, entropy coding, framing and decoder in C17. A wrapper, shelling out to xz, or calling zstd as the core of the independent codec does not meet the latter requirement. Report dependence on all libraries. Implement portable scalar code first. Use C17 for all new code, including test, analysis and benchmark tools. Declarative build files and existing external measurement tools are fine.
4. Proposed primary mission: maximize density on unseen developer data, especially repository snapshots, multi-version source, patches, build output, ANSI terminal streams, JSONL tool events and consented sanitized agent transcripts. Test general-purpose files separately. Never let a favorable synthetic generator decide the headline result.
5. Declare hardware and cost classes before testing. Suggested starting budgets per 100 MiB on one reference CPU core, prorated with a documented startup allowance:

| Track | Encoder | Decoder | Peak RAM encode/decode | Purpose |
|---|---:|---:|---:|---|
| aer live | 1 second | 0.5 second | 64/32 MiB | Interactive streams |
| aer archive · primary | 120 seconds | 10 seconds | 1 GiB/256 MiB | High-density developer archives |
| aer maximum | 2 hours | 2 hours | 8/8 GiB | Expensive high-ratio research |

These are initial research budgets, never achieved figures. Record any changes before the first holdout run. A separate unconstrained reference table should include algorithms that miss these budgets and explain why. Compression ratio comes first within each feasible class. Select lower decoder RAM, faster decode, then faster encode as tie-breakers. Preserve the full frontier of non-dominated tradeoffs. Also measure multi-threaded scaling separately.

**Ambition** — Beat the smallest eligible reference total by at least 3% on untouched developer archives. A smaller reproducible gain is worth reporting with its limits. If no win survives, identify the champion by workload, the failure mechanism and the most promising untested change. Never declare universal superiority.

## 2. Survey first, then implement

Create references.csv with family, implementation, upstream URL, pinned release/commit, license, mathematical model, transformations, parser, coder, time/space, determinism, random access, known limitations, feasible levels and command line. Prefer original papers, format specifications, releases and source. Inspect changelogs for additional contenders beyond this starting list. Recheck availability and current versions. Record excluded candidates and reasons. Read and compare concepts independently. Respect implementation and asset licenses.

| Family | References and questions |
|---|---|
| Fast byte matching | [LZ4 and HC](https://github.com/lz4/lz4), Snappy, LZO, LZFSE, LZVN. What are the memory bandwidth, hash probing and copy limits? |
| Deflate | gzip/zlib, libdeflate, Zopfli, [RFC 1951](https://www.rfc-editor.org/rfc/rfc1951). Measure fixed/dynamic trees and lazy versus cost-based parsing. |
| Modern general purpose | [Zstandard](https://github.com/meta/zstd), [RFC 8878](https://www.rfc-editor.org/rfc/rfc8878), [Brotli](https://github.com/google/brotli), [RFC 7932](https://www.rfc-editor.org/rfc/rfc7932). Study repeat offsets, literal contexts, FSE, static and trained dictionaries, long-distance matching and metadata. |
| Deep match search | [XZ/LZMA2](https://tukaani.org/xz/), [7-Zip](https://www.7-zip.org/sdk.html), LZMA, LZHAM, Lzip. Measure match-finder depth, dictionary bytes, recent distance state, literal prediction and range coding. |
| Sorting and context methods | bzip2, bzip3, [libbsc](https://github.com/IlyaGrebnov/libbsc), BCM, [Kanzi](https://github.com/flanglet/kanzi-cpp), PPMd and PPM variants. Investigate BWT, MTF, runs, block size, escape models and memory. |
| Very high density | [PAQ8PX](https://github.com/hxim/paq8px), [cmix](https://github.com/byronknoll/cmix), [ZPAQ](https://github.com/zpaq/zpaq), and relevant open entries from the [Hutter Prize](https://prize.hutter1.net/) and [Large Text Compression Benchmark](https://mattmahoney.net/dc/text.html). Distinguish general methods, text-specific preprocessors and decoder-inclusive scoring. |
| Structure-aware | [OpenZL](https://github.com/facebook/openzl), [CLP research](https://www.usenix.org/conference/osdi21/presentation/rodrigues), columnar encodings, variable isolation, integer packing, token dictionaries and reversible preprocessing. Test assumptions on messy mixed data. |
| Entropy and parsing | Canonical Huffman, binary and multi-symbol range coding, rANS, tANS/FSE, adaptive mixtures and sparse contexts. Study [bit-optimal Lempel-Ziv](https://arxiv.org/abs/0802.0835) and [bicriteria compression](https://arxiv.org/abs/1307.3872). Identify exactly which optimality assumptions survive implementation. |
| External references | Compare current publicly available commercial tools such as RAR where licensed and reproducible. Record version and method. Do not reverse engineer protected components. Use [lzbench](https://github.com/inikep/lzbench) as a discovery and throughput tool. Independently measure complete framed artifacts. |

For every serious contender, reconstruct its design in your own words, make a measurable prediction about when it wins and test that prediction. Build an interaction matrix. Combining winning parts can lose when they model the same redundancy or change the statistics needed by the next stage.

## 3. Mathematical obligations

Keep proofs/, including assumptions, definitions, derivations, counterexamples and executable checks. Unproved hypotheses belong in experiments/, not in the theorem list.

**Counting bound.** There are 2^n strings of n bits but only 2^n−1 shorter strings. An injective lossless map cannot shorten them all. For a fixed decoder and an independently delimited file, at most 2^(n−k+1)−1 strings can occupy at most n−k bits for 1 ≤ k ≤ n. State stronger constraints only with their assumptions. Implement a raw fallback with an explicit worst-case bound including every framing byte.

**Source model.** Measure zero-order and conditional empirical entropy, run statistics, long matches, alphabet, repetition distance and cross-file similarity. Empirical zero-order entropy is not a universal lower bound. For predicted probabilities q, track negative log likelihood Σ −log₂ q(xᵢ | history) plus the cost of representing the model. Reconcile this with emitted bits including rounding, probability quantization, restarts and flush. Never confuse predicted bits with actual archive size.

**Reversibility.** Define each transform as a byte map with a deterministic inverse. Prove total decoding of encoder outputs, bounded reads/writes, overlap semantics, termination, identical initial state, integer arithmetic, coder normalization, deterministic probability updates, final-state handling and model identity. Compose inverses in reverse order. Define tie handling, endianness and overflow behavior. Hardware-dependent floating-point rounding must never affect bitstream interpretation.

**Local optimality.** For a fixed parse graph and fixed additive bit costs, use D[n]=0 and D[i]=min over legal edges (i,j,t) of cost(i,j,t)+D[j]. Prove by induction on suffix length. Include literal runs and match length/distance cost classes. Test against exhaustive enumeration on tiny inputs. If recent distances, dynamic probabilities, alignment or table selection affect future costs, include them in state or call the method approximate. Reprice iteratively, store actual best bytes and detect cycles. A shortest parse with frozen prices need not give the smallest final stream.

**Adaptive partition.** For independent reset blocks on candidate boundaries, minimize C[j]=min over i<j and legal modes m of C[i]+cost(i,j,m), C[0]=0. Include restart, mode tag, dictionary and index costs. Account for a block-count header or other global costs explicitly. Analyze O(K²M) edge evaluations on K boundaries and M modes plus actual edge coding cost. Restrict segment lengths and cache reusable work. Prove pruning rules or label them heuristic. Never assume independent blocks when probability history crosses a boundary.

**Opportunity accounting.** Compute an oracle using real candidate output sizes plus charged tags. Compare raw, each single mode, per-input exact selection, bounded search and the cheap learned selector. Measure regret in bytes, regret by family and extra CPU. A per-file selector over competitors is a separately labeled ensemble. Compare the independent implementation against both. For deployment, prefer a cheap selector if the exhaustive alternatives buy negligible savings. No file identity or test-set-specific features.

## 4. Research branches

Start with a frozen control. The C17 lab under lab/ is an optional transform experiment with an external Zstandard backend. Reproduce it first when available. When absent, reconstruct the S0 control from the specification below. It is not the independent codec. Ignore its synthetic log result when evaluating generalization. Keep all measurements for losing inputs.

1. Establish raw blocks and RLE, canonical Huffman and a scalar LZ reference. Add a bitstream reader, golden vectors, CLI, integer size bound and reference decoder before tuning.
2. Compare match finders using hash chains, binary trees and suffix-based offline candidates. Record recall against a slow exact oracle on short blocks. Evaluate greedy, lazy, exact fixed-price and bounded state-aware parsing. Isolate offsets, length codes, literal streams and repeat distances.
3. Build at least two entropy backends. Compare fixed, per-block, online and mixed context probabilities. Measure precision, model bytes, escape cost, initialization, decode RAM, cold-start and deterministic agreement. Prove all nonzero symbols remain representable.
4. Test reversible source preprocessing. Preserve whitespace, comments, byte spelling, indentation, line endings, identifiers, path prefixes, JSON escapes and numeric formatting. Separate repeated literal scaffolding from changing fields. Test column grouping, modular deltas, signed mapping and run coding. Exact fallback handles malformed records and binary segments. Try a stable no-schema digit-column model against a richer parser. Measure drift from inserted or missing fields.
5. Test repeated code across versions with a rolling match window or content-defined segments. Include dictionary transmission, chunk references and index. Charge every byte for shared state unless the entire comparison uses an identical pre-agreed dictionary. Confirm a fresh decoder works with the transmitted artifact alone.
6. Compare block sorting and context mixing against LZ on harder text. Investigate compact hashed contexts, quantized adaptive mixtures and explicit escape models. Test hard upper bounds on memory and time. Only claim novelty after a serious prior-art search.
7. Design a genuinely new candidate based on the observed largest residual. Give it a falsifiable hypothesis, derivation, implementation, ablation and a deliberately hostile counterexample. Compare with additional effort spent on the strongest existing method at the same budget.
8. Profile only after correctness. Eliminate redundant passes, allocations and copies, then measure cache layout, streaming boundaries, branch behavior, compiler vectorization, runtime-selected C intrinsics and worker count. Avoid undefined behavior. Keep the scalar reference and cross-platform bitstream tests.

## 5. Format, API and safety

Write FORMAT.md before the first production encoder. Version the format. Specify magic, flags, content size handling, maximum window and block sizes, compressed lengths, raw blocks, dictionaries, checksums, independent reset points, optional seek table, termination, truncation policy and extension handling. Keep a streaming path with bounded memory. Account for zero-length streams and final-block metadata.

Create a standalone C17 library and CLI with pack, unpack, test, list and bench commands, binary stdin/stdout, explicit errors, sparse or partial input handling, caller-chosen memory/output limits and no silent overwrite. Keep exact byte compression distinct from optional directory metadata. Do not delete original files. Avoid archive extraction outside the requested location. Use maintained libraries for standard integrity primitives. No networking, telemetry or mandatory external model in the independent decoder.

Expose version, compress_bound, workspace sizing, one-shot encode/decode and streaming init/update/finish/free with documented ownership, allocator hooks, deterministic error states and consumed/produced lengths. Demonstrate all chunk boundaries including zero-length calls. Reject malformed, truncated and oversized input before unbounded allocation. Test checksum failures explicitly. Protect original data with temporary output and atomic publication only after success.

## 6. Evidence and comparisons

Freeze corpus, split, metrics, tuning allowance, failure rules and resource limits before evaluating. Use public datasets under their terms, such as Silesia, Canterbury, enwik8 and enwik9, plus independently sampled code, logs, JSON, tabular data, executables, media and already-compressed inputs. Treat common public corpora as descriptive benchmarks, not guaranteed unseen data. Include a separate unpublished evaluation pool. Split by entire project, generator family and history, never random lines. Remove duplicates and near-duplicates across splits. Do not train on a later revision of a test repository. No personal logs, credentials or private data without explicit authorization.

- Include tiny files, 1 KiB–1 MiB messages, 1–100 MiB streams and multi-file snapshots. Separate individual, solid archive, stream and random-access profiles. Give competitors the same file ordering and history access. Compare API payloads and complete files in separate tables. Match integrity and metadata guarantees or show the differences. Report a supplementary decoder-inclusive score for specialized models.
- Pin tool versions and document command lines. Start with gzip 1/6/9, bzip2 1/9, xz 3/6/9/9e, 7z LZMA2 and PPMd, Zstd 1/3/6/9/12/15/17/19/20/21/22 and tuned long windows, Brotli 4/6/9/11, LZ4 fast/HC, plus eligible BWT, context and structure-aware contenders. Tune dictionaries on training only. Confirm all exit statuses and round trips. Do not omit a slow champion without explaining the resource boundary.
- Report input bytes N, complete compressed bytes B, bits/byte 8B/N, compression factor N/B and relative savings 100(1−Bcandidate/Breference). For empty input report bytes, no division. Show aggregate ΣB/ΣN, per-family totals, median per-file change, tails and worst regressions. Use the best eligible fixed baseline chosen on validation and separately show the strongest observed holdout rival and the charged per-file oracle.
- Record wall and CPU time, peak resident memory, allocations, process tree, decoder size, time to first output, sustained MiB/s and random-access amplification. Use matched CPUs, thread count, compiler, temperatures and memory limits. Separate I/O, process startup and in-memory codec measurements. Randomize paired run order. Start with 30 independent timing blocks where feasible and label smaller trials exploratory.
- Compressed byte counts for deterministic inputs are exact. Repeating compression does not increase sample diversity. For generalization estimate uncertainty by paired bootstrap resampling independent project clusters, recalculating the total ratio per resample. For timing resample paired runs. Save seeds, use ≥10,000 resamples and control multiplicity for multiple primary claims. If the sample is too small, publish exact sample deltas only.
- For a decisive headline require the declared threshold on the sealed pool, no correctness failures, compliance with all resource limits and evidence of a gain across independent project clusters. Never tune on a revealed holdout and keep calling it untouched. Freeze the candidate before testing. If tuning resumes, obtain a fresh holdout before another confirmatory claim.

Complete the spacecraft work in section 8 before applying the final stopping test.

## 7. Iteration and completion

Repeat hypothesis → bound → counterexample → test → implementation → actual bits → profile → ablation → updated bound. Keep experiments.csv with hypothesis, predicted bytes, measured bytes, revision, corpus IDs, time, RAM, correctness, keep/revert and next step. Save the best feasible candidate after each pass. Roll back regressions without losing evidence. Use separate branches for competing ideas.

For correctness run a simple independent decoder, round trips, exhaustive small-alphabet cases, differential tests, corrupted frames, boundary lengths, random chunk schedules, dictionary mismatches, output limits, fuzzing, ASan, UBSan, leak checks, multiple compilers and x86_64/arm64 checks when available. Describe test coverage and proof gaps. A finite suite cannot certify every input.

Keep optimizing until three distinct, well-powered iterations deliver less than 0.1% validation size improvement at the target budget, the strongest residual hypotheses are tested or quantitatively bounded and no simpler equal-density variant remains known. If time or hardware runs out, checkpoint as incomplete. This is a practical stopping rule over tested alternatives. Never claim a global optimum. Stop immediately for any correctness failure, fix and revalidate before accepting other improvements.

Deliver buildable source, C API and examples, portable decoder, format spec, proof notes, conformance vectors, benchmark harness, corpus and version manifests, commands, raw results, plots, failures, negative results, license inventory and a short decision memo. Report precisely which codec won, where, with what budget, and how to reproduce it. Name the most promising next experiment even if a target was met.

## 8. Mandatory spacecraft research track

**Question.** Can flight-proven ideas for correlated samples reduce the complete byte count of ordinary developer archives at acceptable resource cost? Keep a second, separately scored scientific workload. Do not mix the two scores to manufacture a win.

### 8.1 Flight evidence and standards

Read the linked reports. Record mission, instrument, sample precision at the compressor input, transformations before coding, compressor mode, exactness boundary, project constraints and page number. Label each item as reported mission use, documented capability, technical standard or proposed experiment. Never infer that a particular CCSDS edition flew on a rover from it being a space standard.

| Evidence | What to investigate |
|---|---|
| [JPL report 42-156, pp. 1–2, Spirit and Opportunity](https://tda.jpl.nasa.gov/progress_report/42-156/156I.pdf) | The early flight report records ICER and a modified LOCO. Examine why the team typically chose predictive LOCO for exact recovery, even though ICER can reach lossless reconstruction. Compare computation and size separately. |
| [JPL report 42-155, ICER design](https://tmo.jpl.nasa.gov/progress_report/42-155/155J.pdf) | Study reversible integer wavelets, bit planes, progressive order and damage containment. A prefix is not the lossless archive. Charge all required refinements. |
| [Curiosity Mastcam and MARDI instrument description, § on lossless imaging](https://doi.org/10.1002/2016EA000252) | For Mastcam, compare grouping samples by color and predicting from the preceding same-channel sample with predicting across interleaved components. Differentiate exact coding of the supplied 8-bit values from any earlier sensor companding. |
| [Perseverance Mastcam-Z data product description, p. 9](https://planetarydata.jpl.nasa.gov/img/data/mars2020/mars2020_mastcamz_sci_calibrated/document/mastcamz_derived_product_sis_v1.3.pdf) | Study the lossless predictive Huffman path separately from JPEG and the preceding instrument processing. Test whether a small static or transmitted table beats Rice after accounting for table bytes. |
| [CCSDS active standards](https://ccsds.org/publications/bluebooks/) and [image compression technical report](https://ccsds.org/Pubs/120x1g3.pdf) | Pin 121.0-B-3 for adaptive lossless coding, 122.0-B-2 for image coding, 122.1-B-1 for spectral preprocessing and 123.0-B-2 for multispectral/hyperspectral prediction. Check current corrigenda and superseding editions. Only exact settings qualify. |
| [CCSDS spectral compression technical report](https://ccsds.org/Pubs/120x2g2.pdf) and [test vector location listed in the report](https://cwe.ccsds.org/sls/docs/sls-dc/123.0-B-Info/TestData/TestVectors-B2) | Study causal spatial/spectral prediction, bounded arithmetic and sample-adaptive entropy coding. Fetch available official vectors and check their stated version and precision. |

Use published algorithms and original C17 code. Do not infer bitstream compatibility from similar performance. Claim standards compliance only after independent interoperability and conformance testing. There is no flight qualification or NASA endorsement.

### 8.2 Experiments, in order

**S0 · Reproduce.** Use the C17 experiment in lab/ when supplied. For a fresh implementation, replace ASCII digits with ASCII zero markers in the byte stream and append the digit values as separate ASCII lanes in order of digit ordinal per line. Use 64 lanes, with the last absorbing all subsequent digits. The marker count determines the length of the tail. For the predicted variant, initialize each prior digit to numeric zero and store residual digits as ASCII. Compare whole-file raw and every Zstd-backed variant with a one-byte selector, recording full bytes. If libzstd is unavailable, implement and test the reversible transforms alone and flag the missing comparison. The optional lab uses the earlier Zstd 19 pipeline, including plain, raw, stride and digit-column choices. It adds a same-lane predictor with residual r = (x + 10 − previous) mod 10. Reset the 64 lane histories per file. Reset the ordinal at LF only. Saturate ordinals at 63. Recover x = (previous + r) mod 10, update from the recovered digit, and preserve every non-digit byte. Compare columns and predicted columns even when neither wins. Evaluate the extra encoder time separately. Existing fixtures are development data.

**S1 · Adaptive Rice.** Author a small independent C17 bit writer and reader. Begin with bytes, then 8-, 10-, 12- and 16-bit integers. Compare zero, preceding sample, preceding sample in channel, previous row, two-point extrapolation and median edge prediction. Compute residuals with widened integers. For signed e map to u = 2e for e ≥ 0 and u = −2e−1 otherwise. Invert even and odd cases explicitly. For wrapped decimal digits compare the centered representative in [−5,4] with an uncentered residue. Validate alternating extremes. A raw bypass is mandatory.

For each block compare k from 0 to a declared maximum, run-of-zero and raw modes. Charge the mode, k, reset information, transmitted seeds, field width and padding, even for short final blocks. For ordinary Rice the exact unpadded payload length is

    L(k) = n(1+k) + Σ floor(u_i / 2^k).

Prove this by counting unary quotient, delimiter and remainder. In a widened checked accumulator, stop evaluating an option when its partial cost cannot beat the incumbent under the declared tie break. Bound decoder quotient by the legal source range and remaining bitstream. Never allocate from an unchecked length. Unit test raw and zero runs, quotient limits and truncated unary codes. Test more than one block length, including 8, 16, 32 and 64. Use the same input to compare a full standard implementation when available. A custom Rice stream is an aer variant.

**S2 · Reversible channel splitting.** Compare row-major bytes, deinterleaved raw channels, predicted channels and prediction without splitting. Test fixed-width binary samples, digit ordinals, field ordinals, recurring source tokens and event keys. For numeric spans preserve leading zeros, signs, separators, exponents, whitespace and original spelling. Include a literal escape path for long or malformed spans. Never parse textual values through floating point. Charge the complete layout stream and all exception bytes. Compare a global predictor choice to per-lane choices with their masks, initial values and block headers. An ideal selector for separate streams can be wrong when a shared backend carries state.

**S3 · LOCO-inspired spatial prediction.** On true 2D samples define A as left, B as above and C as upper-left. Try median(A,B,A+B−C), compare against simpler predictors, then test causal edge contexts, run coding and context bias correction. Specify first row, first column and first sample. For developer data use a virtual grid only when rows and columns are reproducibly aligned. Ragged fields must retain a reversible mask or derive their alignment from already decoded bytes. Include reordering cost. Use JPEG-LS lossless as a separate matched image baseline.

**S4 · Wavelets and progressive coding.** Implement an integer lifting control, then compare the exact reversible transform paths described in ICER and CCSDS 122. Specify filter coefficients, rounding of negative values, edge extension, extra precision, tile boundaries and inverse order. Validate odd and single-element dimensions. Compare bit-plane coding with direct prediction. Measure independently decodable segment sizes, restart overhead and the amount that remains recoverable after a simulated lost segment. Never count damaged or partial output as an exact recovery.

**S5 · Inter-band prediction.** Compare bands within a real spectral cube and fields within an aligned developer stream. Use causal predictors involving already reconstructed neighbors, with explicit fixed-point update, rounding, saturation and resets. Test one prior band, several prior bands and no inter-band context. Charge all parameters. Reorder fields and insert missing values to expose overfitting. Include 122.1 and 123 exact-mode references where reproducible.

**S6 · Reject unnecessary complexity.** On training and validation only, measure which families benefit enough to justify activation. Learn a cheap gate using sample correlation, repeated field counts and residual histograms. Charge the signal and CPU cost. Keep a general-purpose fallback. Compare the gate with exhaustive selection, forced-on, forced-off and the strongest eligible tuned rival. If prediction loses, retain the negative result and leave the mode off by default.

### 8.3 Scientific data and evaluation

- Use [NASA Planetary Data System](https://pds.nasa.gov/) products with recorded product identifiers, label and payload URLs, instrument, acquisition group, calibration, original bit depth, endianness and file checksum. Prefer documented uncompressed or losslessly returned samples. Keep unknown or already lossy provenance in a separate category. Never infer raw sensor quality from decoded images. Exclude promotional JPEGs from the raw benchmark.
- Select independent scenes grouped by sol, camera and observation sequence. Keep related frames together. Add a public spectral test set from the CCSDS report. Keep official conformance vectors separate from evaluation. If access fails, provide the missing identifiers or links and proceed with labeled fixtures. Never label simulated input a rover measurement.
- Run two distinct contracts. Sample-exact uses the same canonical bytes and known shape for every contender. File-exact includes every original header, label, unused bit, alignment byte, suffix and sidecar needed to reproduce the declared input set. Show shape metadata costs explicitly. Never compare a sample stream against an entire archival file.
- For each family report complete bytes, bits/sample, peak working set, cycles/sample where measured, encode/decode MiB/s, maximum output expansion, time to first block, seek distance and unverified assumptions. Report actual joules/sample only with a calibrated energy measurement. Record platform and collection method. Restrict resource claims to that platform.
- Stress constant values, ramps, sensor noise, hot pixels, abrupt changes, alternating extremes, sparse numbers, shuffled and variable-width rows, missing channels, incompressible inputs, invalid sizes and interrupted reads. Include a baseline with equivalent random access and integrity features.
- Provide proofs of inverse composition, state agreement by induction over reconstructed samples, overflow and bounded decoding. Provide an ablation table showing the contribution of grouping, prediction, residual mapping, entropy backend and selector overhead independently. The final recommendation must say which feature to keep for which workload, what to discard, and why.

### 8.4 Completion checklist

Produce flight-evidence.md, spacecraft-experiments.csv, a public data manifest, a test-only C17 reference implementation, byte-exact test vectors, corruption tests, complete measurements and a short decision on whether each candidate belongs in the production codec. Mark unavailable official data, conformance or benchmarks as outstanding. Keep all original general-purpose goals and evidence rules in force.

