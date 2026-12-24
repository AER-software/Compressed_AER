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
* **Wavelets** (with bit planes) match LOCO within 1% on single images at 43–67% of its encoding speed and 28–42% of its decoding speed, and lose 16% on CRISM.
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

## Resources (one M2 Pro, shared machine, load 8-12)

`measure.sh`, all 24 scenes, every decode compared, medians of 5; rows in `results/resources.csv`. Mean cycles per sample, encode / decode. First block: range over single scenes.

| Method | Mastcam 8b | MER 8b | MER 12b | CRISM 12b | First block | One sample needs |
|---|--:|--:|--:|--:|---|---|
| LOCO, one segment per plane | 104 / 89 | 122 / 105 | 134 / 116 | 87 / 71 | 16 rows, 0.02-0.67 ms | the whole plane |
| LOCO, 16 strips | 105 / 90 | 123 / 106 | 134 / 117 | 89 / 75 | the same | one strip: at most 69 KB, 65,536 samples |
| Rice, J=16 | 45 / 47 | 51 / 52 | 61 / 58 | 41 / 41 | whole plane, 0.15-21 ms | the whole plane |
| 5/3 wavelet + bit planes | 156 / 214 | 201 / 266 | 304 / 415 | 131 / 173 | whole plane, 0.5-142 ms | the whole plane |
| Inter-band, one previous band | | | | 80 / 90 | one band, 0.3-3.4 ms | every band before it |

* Peak memory is at most 17 MiB per process, which holds the input, the coded data and the decoded copy.
* **Equal access and integrity.** xz -9e with one block per strip, an index and CRC32 per block gives the same access. Bytes, 16 LOCO strips against it:
  Mastcam 4,088,904 / 4,595,072, MER 8b 4,690,423 / 5,066,948, MER 12b 2,819,653 / 3,393,024, CRISM 3,158,624 / 3,919,360 (-7 to -19%).
  Our strips carry lengths but no checksum; 4 bytes per strip would add 256 bytes to a Mastcam image and at most 3,300 to a CRISM cube. On one CRISM cube (msw0000395c) the xz blocks cross band borders and are slightly larger than our strips.
* **Largest expansion** (from the code lengths, not measured): Rice b + 4/J bits per b-bit sample plus 27 bytes. LOCO has no raw mode; its longest code is
  24 + 1 + (b+1) bits, 4.25 times an 8-bit sample. A production coder needs a raw fallback per strip.
* No energy figure: there is no calibrated meter here.

## Drift (S5): reordered and missing fields

First 1 MiB of 8 validation logs, frozen contexts against the base mixer on the same changed input, all decoded (`drift.sh`, `results/drift.csv`):

| Input | Base | + 4 structure contexts | + 3 generic controls |
|---|--:|--:|--:|
| unchanged | 405,722 | 349,057 (-13.97%) | 395,797 (-2.45%) |
| one new field order for the file | 461,172 | 415,381 (-9.93%) | 451,363 (-2.13%) |
| each field missing with chance 1/8 | 456,649 | 423,405 (-7.28%) | 442,363 (-3.13%) |
| new field order on every line | 796,174 | 761,520 (-4.35%) | 776,604 (-2.46%) |

Predictions were written first (`results/drift-predictions.txt`). Right: about half the gain is left with missing fields, and no file got larger than the base.
Wrong: a new fixed order costs 4 points, not under 3, and random order keeps 4.35%, not under 3%. The contexts need no gate.

## Spectral wavelet (S5, the idea of CCSDS 122.1 with 122.0)

A 5-level 5/3 wavelet across the bands before a 3-level 9/7 per band: 3,122,412 bytes on the five CRISM cubes against 3,169,907 without it (-1.5%, worse on 3 of 5).
One previous band with column sums needs 2,421,848. Discard. This is our own bitstream (`results/spectral-wavelet.csv`), not a 122.1 conformance result.

## Digit residues (S1)

Residue (x - previous) mod 10 of the S0 digit lanes, one Rice stream per lane, 16 val files (`digits.c`, `results/digit-residues.csv`): plain digits 4,251,145 bytes,
uncentred residue 3,154,004, centred in [-5,4] 3,071,067 (-2.6%; predicted about -3%). Centred is smaller on 15 of 16 files; gtk-ci.log is 5.0% larger.

## Outstanding

* Official CCSDS 123 vectors need a login, so conformance is untested. The vectors here are our own encoder's output, except four Rice vectors worked by hand.
* 24 image products is a small sample. The mixer learning rate was tuned on three training files.
* Except for the drift test, predicted sizes were not written down before the runs.
* These formats have no checksum. The production container must supply one.

Missing channels, variable-width and shuffled rows, and interrupted reads are tested by `stress.c` and `vectors/interrupted.sh` (part of `make check`).
