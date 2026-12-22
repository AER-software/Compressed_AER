# Decision: which spacecraft ideas belong in the codec

Measured on 24 public PDS products (`data/manifest.csv`) and the train/validation developer corpus.
Every row is in `spacecraft-experiments.csv`; raw results are in `results/`.
No claim of CCSDS conformance, flight qualification or novelty is made.

## Recommendation

1. **Put structure into the mixer as contexts. Do not reorder the bytes.** Four contexts (column
   position, previous value of the same field, row key, structure-selected weights) save **5.78%** on 16
   validation files at 1 MiB, all decoded and compared. Adding three generic contexts instead saves 1.55%.
2. **Use MED and residual contexts for recognised image or fixed-stride data only.**
3. **Do not ship the lane transforms** if the production backend is a mixer.
4. **Do not ship wavelets, adaptive Rice or run mode** for developer data. Run directly on 1 MiB of text,
   the best image coder needs 763,339 / 774,916 / 820,325 bytes on zookeeper.log / caddy.tar /
   hermes.jsonl. xz needs 19,583 / 177,959 / 99,983 (`results/imagecoders-on-text.csv`).

## Developer data (complete bytes, frozen on train)

| Validation set | Base mixer | + 4 structure contexts | + 3 generic controls |
|---|---:|---:|---:|
| 16 files, 1 MiB each, decoded | 1,769,935 | 1,667,577 (−5.78%) | 1,742,512 (−1.55%) |
| 7 files, up to 8 MiB each, decoded | 3,914,559 | 3,549,066 (−9.34%) | 3,836,040 (−2.01%) |

On the same 1 MiB prefixes xz -9e gives 1,998,616 and zstd -19 gives 2,074,986 bytes.

| Workload | Change | Decision |
|---|---|---|
| Machine and CI logs (gtk-ci, hpc, zookeeper, hadoop) | −14.6 to −39.3% | keep |
| Other logs | −5.0 to −8.9% | keep |
| Regular JSONL (wikimedia) | −24.7% | keep |
| Free-text JSONL (hermes) | −0.7%; controls do better at −1.35% | no harm, no reason to use |
| Source archives and patches | −0.5 to −5.8% | keep if the time budget allows |
| Own Mach-O binaries (3 files, exploratory) | text set −1.5%; MED+RESID −8.0% | test on more binaries before deciding |

**Main uncertainty.** The base mixer has no match model and no deduplication. Production will have
both, and they may already capture part of this gain. It must be measured again there. The prototype
runs at about 1 MiB per CPU-second on a busy host, roughly ten times below the decode target. The four
contexts added about 50 MB of memory. On the three binaries the best mixer result (79,781 bytes) still
loses to xz (77,684).

## Selector (S6), lanes in front of an LZ coder

| Policy, 16 validation files | zstd -19 | regret | xz -9e | regret |
|---|---:|---:|---:|---:|
| Off | 2,075,002 | 67,918 | 1,998,632 | 50,336 |
| Forced on | 2,066,323 | 59,239 | 2,009,860 | 61,564 |
| Threshold learned on train | 2,073,066 | 65,982 | 2,000,184 | 51,888 |
| 64 KiB trial with zstd -3 | 2,014,431 | 7,347 | 1,953,236 | 4,940 |
| All seven modes | 2,007,084 | 0 | 1,948,296 | 0 |

The learned threshold did not transfer. A short trial recovers about 90% of the possible gain, for
seven transforms of 64 KiB per file. Its one miss is hermes.jsonl. Totals include the mode byte.

## Images: ablation (sample-exact, bits per sample)

| Step | Mastcam 8b | MER 8b | MER 12b | CRISM 12b |
|---|---:|---:|---:|---:|
| Flight stream, or rate in the label | 4.389 | 4.437 | 7.172 | – |
| *Grouping:* adjacent pixel, MED, Rice | 4.916 | 4.932 | 7.597 | 2.620 |
| … same-colour reference | 3.524 | | | |
| … colour planes split | 3.528 | | | |
| *Prediction* (grouped, Rice): previous sample | 3.563 | 4.949 | 7.724 | 6.158 |
| … MED | 3.528 | 4.932 | 7.597 | 2.620 |
| *Mapping:* zigzag instead of bounded | 3.556 | 4.932 | 7.597 | 2.620 |
| *Backend:* Golomb per sample | 3.375 | 4.750 | 7.487 | 2.432 |
| … + contexts | 3.380 | 4.715 | 7.358 | 2.455 |
| … + bias correction | 3.069 | 4.446 | 7.140 | 2.424 |
| Best wavelet + bit planes | 3.065 | 4.429 | 7.103 | 2.820 |
| One previous band, column sums | – | – | – | 2.220 |
| Mixer with image contexts | **2.701** | 4.368 | 7.272 | **2.023** |
| JPEG XL e7 | 2.802 | **4.361** | **7.070** | 2.221 |
| JPEG-LS | 3.057 | 4.448 | 7.152 | 2.312 |
| xz -9e, samples | 3.288 | 4.869 | 8.444 | 2.880 |

* **Grouping** is worth 28% on Mastcam, and all of it comes from predicting within a colour. Moving the
  bytes adds nothing. That is the same lesson as for developer data.
* **Bias correction** is the most valuable coder feature. Residual mapping barely matters.
* **Wavelets** (with bit planes) match LOCO within 1% on single images at 43–67% of its speed, and lose 16% on CRISM.
* **Selector.** A fixed rule per instrument costs 0.6–4.2% over trying every method per scene. The rule was
  chosen on these same scenes, so this is optimistic.
* **Segments.** Splitting into 4, 16 or 64 strips costs 0.3, 1.5 and 4.5% on Mastcam. On CRISM it costs 5, 19 and
  48%. A lost strip leaves the others exact, but the image is not recovered.
* The flight coders had power, speed and segment limits that ours does not. Smaller output here is not
  evidence that the flight choice was poor.

## File-exact, whole archive files (never compare with the table above)

| Family | Original | zstd -19 | xz -9e | Header by xz + our coder |
|---|---:|---:|---:|---:|
| Mastcam, 8 (already compressed in flight) | 6,087,385 | 4,951,936 | 4,880,600 | 4,076,643 |
| MER, 11 | 23,502,848 | 9,530,585 | 8,720,072 | 7,538,530 |
| CRISM, 5 | 17,477,310 | 5,188,035 | 3,344,908 | 2,456,535 |

Labels, headers and trailing bytes are counted. MER and CRISM files were rebuilt and compared. Mastcam
streams were re-encoded bit for bit, using the public fixed Huffman table, which is not counted. The
last column adds verified parts plus 16 bytes of framing; no single container file was written.

## Outstanding

* Official CCSDS 123 vectors need a login, so conformance is untested. The vectors here are our own encoder's output, except four Rice vectors worked by hand.
* No energy, cycles/sample, time-to-first-block or seek measurements. Speeds are CPU time on a loaded, shared machine.
* 24 image products is a small sample. The mixer learning rate was tuned on three training files.
* Predicted sizes were not written down before the runs.
* Missing channels, variable-width rows and interrupted reads were covered only through generic truncation and random-input tests.
* These formats have no checksum. The production container must supply one.
