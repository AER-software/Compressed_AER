# Independent audit, phase 1

Auditor: session I, no authorship in this project. First revision examined: main `ca8e546`. Re-checked on
`9223bd1` and, briefly, `b00b1ca`. The format may still change, so these results do not carry over to the frozen candidate.

**No data loss and no accept/reject or content difference between src/ and reference/ was found.**

## Findings (as first reported)

| # | Severity | Finding | State |
|---|---|---|---|
| 1 | High (gate) | `make sanitize` fails; STATUS.md said it passes | see "Re-check" |
| 2 | High (budget) | Level 10 planner wraps below zero and picks the slowest model | fixed in 92b9e5f |
| 3 | Medium | No output possible on filesystems without hard links | see "Re-check" |
| 4 | Medium | Hostile frames cost CPU that no limit bounds | see "Re-check" |
| 5 | Medium | Large explicit window silently shrinks the CM tables to 64 KiB | see "Re-check" |
| 6 | Medium (evidence) | Aggregate CPU rule and start-up allowance hide per-file overruns | see "Re-check" |
| 7 | Low | Killed process leaves its temporary file | see "Re-check" |
| 8 | Low | Archive of a private file is world-readable | see "Re-check" |
| 9 | Low | API edges: content_size >= 2^63, empty content memory, sticky TRUNCATED | see "Re-check" |
| 10 | Low | Output names of 246..255 bytes are refused | see "Re-check" |
| 11 | Low (evidence) | Holdout: project identity not auditable; `scratch/b/dl-holdout` lies outside the seal | see "Re-check" |
| 12 | Low (docs) | Proofs and FORMAT.md lag behind the code | see "Re-check" |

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

## Re-check

Full suites on `9223bd1` (contract C-0.6); short probes on `b00b1ca`, the current main. "Fixed" means seen, not read.

| # | Result |
|---|---|
| 1 | Fixed. `make sanitize` exits 0 on 9223bd1, all 1747 conformance checks included |
| 2 | Wrap fixed. Residue: finding 15 |
| 3 | Fixed. exFAT: pack and unpack work, an existing file is refused and intact |
| 4 | Fixed by the restart distance: 1307 hostile bytes, 6.5 MB of output, 0.30 s against 0.88 s allowed |
| 5 | Fixed. `-w 28` from stdin: 133,580 bytes, same as the default |
| 6 | Open as a reporting duty, numbers below |
| 7, 8, 10 | Fixed (INT, TERM, HUP leave nothing; 600 stays 600; 250-byte name works) |
| 9 | Fixed at b00b1ca: `audit/api` reports 0 deviations |
| 11 | Documented in PROTOCOL.md at b00b1ca. That nobody opened `dl-holdout` earlier cannot be proven |
| 12 | proofs/ updated for C-0.6 at b7db654; the new text was not reviewed |

New findings from the re-check:

| # | Severity | Finding | State |
|---|---|---|---|
| 13 | Low | The signal handler replaced an ignored SIGHUP, so `nohup aerc pack` died on hangup | fixed at b00b1ca |
| 14 | Low | Level 10 with resets closer than 64 KiB stored blocks RAW: leveldb.tar `-b 16384 -r 1` 808,496 bytes, level 9 262,150 | fixed at b00b1ca (192,368); resets are spaced wider than asked, as aer.h now says |
| 15 | Low (density) | The planner counts incompressible bytes as mixed although they end up RAW. 8 MiB of text costs 306,024 bytes alone and 335,546 (+9.6%) behind 4 MiB of random data, at 41% of the CPU limit | open |
| 16 | Medium (headline) | Level 10 is over the CPU limit on solid-train | open |

**6 and 16. CPU of level 10**, computed from the committed bench/results/raw/c06 (lead's timings, not repeated by me):

| split | bytes | decode s / limit | share | without the 0.25 s allowance | files over their own limit |
|---|--:|--:|--:|--:|---|
| val | 5,783,210 | 11.94 / 14.24 | 84% | 117% | zlib.tar 199%, wikimedia.jsonl 107%, libuv.log 106% |
| train | 4,118,212 | 10.42 / 11.85 | 88% | 137% | requests.log 126%; ghe-b.jsonl, jq.patch, lua.tar 102% |
| solid-val | 6,092,400 | 9.84 / 10.49 | 94% | 96% | - |
| solid-train | 4,395,283 | 7.87 / 7.85 | 100.2% | 104% | itself |

PROTOCOL.md rule 5 requires eligibility on `solid-*`. Read strictly, level 10 at C-0.6 is not eligible; solid-val is borderline under rule 4. Both
need a quiet repeat, and preferably more margin, before the freeze.

## Checked

| What | Revision | Result |
|---|---|---|
| Clean clone, clang: test, test-math, test-reference; `make sanitize`; bench-smoke | 9223bd1 | exit 0, no compiler warnings |
| gcc-14: same three suites | 9223bd1 | exit 0; one compiler warning, `-Wmaybe-uninitialized` in tests/math/parsing.c (the others are linker driver notes) |
| x86_64 under Rosetta: same three suites | 9223bd1 | exit 0, no warnings |
| Archives of arm64 and x86_64 builds: identical, each decodes the other's | 9223bd1 | 21 of 21 (3 files, 7 levels); clang against gcc 14 of 14 |
| `audit/diff`, levels 1-5 / 6-9 / 10-11, random window, block, reset and chunking, src/ and reference/ | ca8e546 | 61,500 / 8,200 / 1,650 cases, no failure |
| same | 9223bd1 | 6,000 / 1,200 / 250 cases, no failure |
| `audit/diff`, larger inputs | 92b9e5f | 60 LZ and 12 CM cases, no failure |
| `audit/mix`: mixed block types, all models, random LZ parses, then mutants | ca8e546 | 2,360 frames, 23,280 mutants; 1,560 of the frames under ASan+UBSan |
| same | 9223bd1 | 2,360 frames, 23,280 mutants; 1,560 of the frames under ASan+UBSan |
| Same frame, both decoders: accept or reject, content, consumed bytes | all | always equal (the error name may differ, as FORMAT.md 5 allows) |
| Encoder heap at most `aer_encoder_memory`; decoder heap at most `max_memory` for 200 limits per level | both | holds |
| Peak RSS on 107 MB of val, default settings | 9223bd1 | pack 405 MiB, decode 132 MiB |
| CLI: overwrite, symlink, signals, full disk, exFAT, closed descriptors, directories, trailing data | ca8e546, 9223bd1 | as listed above |

`mix` hung twice for over an hour at ca8e546/92b9e5f. The fault was in the harness (it waited for output space it never offered); the same case passes with
the loop fixed. The jobs behind it in the queue did not run at those revisions.

## Baseline

I tried seven rivals that bench/codecs.txt lacked, on val with the project's own `bench` (audit/codecs_challenge.txt). **No eligible one beats xz-lc4-d64m, so the
choice stands.** CPU times here are from efficiency cores, so only their ratios mean anything.

| rival | bytes | against xz-lc4-d64m | why it does not replace it |
|---|--:|--:|---|
| xz-lc4-d64m (control) | 7,163,948 | - | matches the published figure |
| kanzi TEXT+UTF+LZP, TPAQ, 32 MiB blocks | 6,393,370 | -10.8% | decode RSS 282 MiB, limit 256 |
| 7z LZMA lc=8 | 7,187,302 | +0.3% | larger |
| kanzi LZX + TPAQ / LZX + CM | 8,992,317 / 9,045,950 | +25.5% / +26.3% | larger |
| kanzi ROLZX + TPAQ | 12,447,372 | +73.7% | larger |
| bsc -b64 -m3 -e2 | 12,925,638 | +80.4% | larger |
| small zpaq model | - | - | my method string was invalid; the lead reports 8,172,038 with a corrected one |

The kanzi LZP row misses by 26 MiB of RAM only. It should be quoted next to the headline as the strongest near miss.

## Not checked

- Contract C-0.7. Nothing here covers a format that is still to change.
- Content above 4 GiB, where 32-bit positions wrap (`audit/wrap.c` is ready, never run).
- Timings: none of mine are precise, and I did not reproduce the val table for aerc.
- libFuzzer or coverage-guided fuzzing, MemorySanitizer, real x86 hardware, Linux, big-endian or 32-bit targets.
- Power loss during publication; the directory is not fsynced.
- RAR, OpenZL, GLZA, mcm and other tools that are not installed.
- Project overlap of the holdout with train and val, which its manifest does not allow.
- The sealed holdout was not opened or measured, nor was `dl-holdout`.
