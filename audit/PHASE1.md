# Independent audit, phase 1

Auditor: session I, no authorship in this project. First revision examined: main `ca8e546`. Re-checked on `92b9e5f`
(merged here as `43bc739`). The format may still change, so these results do not carry over to the frozen candidate.

**No data loss and no accept/reject or content difference between src/ and reference/ was found.**

## Findings

| # | Severity | Finding | State |
|---|---|---|---|
| 1 | High (gate) | `make sanitize` fails; STATUS.md said it passes | see "Re-check" |
| 2 | High (budget) | Level 10 planner wraps below zero and picks the slowest model | fixed in 92b9e5f |
| 3 | Medium | No output possible on filesystems without hard links | open |
| 4 | Medium | Hostile frames cost CPU that no limit bounds | open |
| 5 | Medium | Large explicit window silently shrinks the CM tables to 64 KiB | open |
| 6 | Medium (evidence) | Aggregate CPU rule and start-up allowance hide per-file overruns | open |
| 7 | Low | Killed process leaves its temporary file | open |
| 8 | Low | Archive of a private file is world-readable | open |
| 9 | Low | API edges: content_size >= 2^63, empty content memory, sticky TRUNCATED | third fixed in 92b9e5f |
| 10 | Low | Output names of 246..255 bytes are refused | open |
| 11 | Low (evidence) | Holdout: project identity not auditable; `scratch/b/dl-holdout` lies outside the seal | open |
| 12 | Low (docs) | Proofs and FORMAT.md lag behind the code | open |

**1. Sanitizer gate.** `src/entropy/cm.c:558`: `z->w1[1][row * 8] + b * MAXIN` leaves the inner `int16_t[24]`. The address is
inside `w1`, so no wrong result is expected, but it is undefined and UBSan aborts in the first CM test, so nothing after it ran.
From `5cf49dc`. Reproduce: `make sanitize`. With only `-fno-sanitize=bounds` added, every test and test-reference passed at ca8e546.

**2. Planner.** `aer.c:268` passed the unsigned `cycles - spent`. After overspending, any restart of the model (block stored RAW, or
`-r`) got a budget near 2^64. RAW blocks were also charged mixer cycles. Reproduce at ca8e546: 4 MiB of random bytes, then the
first 8 MiB of train/fzf.tar, `aerc pack -b 4194304`, then `audit/plan`: model 3 thr 250 instead of model 0 thr 175; decode
1.48 s against 1.45 s (one run, busy machine).

**3. Hard links.** `close_out` publishes with `link()`. On an exFAT image both `pack -o` and `unpack -o` do all the work, then fail with
"Operation not supported" and remove the result. Only streaming to stdout works. `renamex_np(RENAME_EXCL)` / `renameat2(RENAME_NOREPLACE)` or
an `O_EXCL` fallback would keep the no-overwrite guarantee.

**4. Decoder cost.** Each RESET CM block of 7 stored bytes clears the whole model. 707 bytes take 0.26 s with table code 11, about 380 s of CPU
per MiB of input, for 5 bytes of output per block; code 0 costs about 96 s per MiB. `max_output` and `max_memory` do not help. Reproduce:
`audit/reset_dos 100 11`. proofs/02 section 2.4 names RUN as the cheapest attack and max_output as the bound; for time that is not so.

**5. Window.** `cm_size_code` lowers the table size until the decoder fits in 244 MiB. With `-w 28` and unknown content size (stdin) the history alone
exceeds that, so the code drops to 0: leveldb.tar gives 182,854 instead of 135,726 bytes (+34.7%), without a message, and the default
decoder limit then refuses the file. From the code, a known size above 244 MiB with `-w 28` ends the same way (not run).

**6. CPU rule.** On the committed C-0.4 val data level 10 used 14.72 s of 14.24 s allowed in total (103%, already stated there as not
eligible). 4.0 s of that limit is the 0.25 s per-file allowance, and the planner spends 600 M cycles of it per file on modelling, not on
start-up. Without it the limit is 10.24 s and the same data is at 144%. Per file, zlib.tar was at 229% and wikimedia.jsonl at 128%. The headline
should give the per-file overruns and the solid result next to the aggregate. The cycle budget is also calibrated for this CPU only.

**7. Signals.** SIGTERM and SIGHUP leave `OUT.tmpXXXXXX`. There is no handler, so SIGINT should do the same (not run). The target name never appears.

**8. Permissions.** A mode 600 input gives a mode 644 archive under umask 022.

**9. API.** `aer_enc_new` accepts content_size >= 2^63, which FORMAT.md forbids. For content_size 0 the heap peak is 1 byte above `aer_encoder_memory`.

**11. Holdout.** manifests/holdout.csv has no project column, so an auditor can only check hashes (none shared with any other manifest). A keyed or hashed
project id would allow the split rule to be checked. The directory `dl-holdout` was seen by name only and not opened; if it holds the holdout downloads,
the seal is weaker than PROTOCOL.md says.

**12. Texts.** proofs/05 proves a one-byte flush, "exactly 8 decisions per byte" and proposes that state ends at a non-CM block; the format has a
0..4 byte tail, up to 9 decisions, and state that survives other blocks. proofs/01 "Exact values" assumes 2^18 blocks, but level 10 uses 2^24 and levels 6-9
split adaptively. The theorems themselves I checked by reading and found no error.

## Checked

@@CHECKED@@

## Baseline

@@BASELINE@@

## Not checked

@@NOT@@
