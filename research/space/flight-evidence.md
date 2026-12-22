# Flight evidence and standards

Documents were downloaded on 2026-12-22 and the cited pages read directly. Page numbers are the
**printed** page numbers; the PDF page index follows in brackets when it differs. SHA-256 sums of
the files read are in `data/documents.sha256`.

Labels: **RMU** reported mission use · **CAP** documented capability · **STD** technical standard ·
**EXP** proposed experiment (ours).

## Evidence table

| # | Mission / instrument | Bit depth at compressor input | Transforms before the compressor | Compressor mode | Exactness boundary | Constraints reported | Source, page | Label |
|---|---|---|---|---|---|---|---|---|
| 1 | MER Spirit + Opportunity, all rover cameras | 12 bit, or 8 bit after companding | optional 12→8 bit companding, subframing, pixel averaging | ICER for most images (5132 regular images, average 1.13 bit/px) | normally lossy, limited by a byte quota | downlink volume; packet loss | JPL 42-156 pp. 1–3 | RMU |
| 2 | MER, all rover cameras | 12 or 8 bit | as above | modified LOCO (489 regular images, average 6.24 bit/px; 1114 reference-pixel sets, 2.12 bit/px) | exact for the samples *given to* LOCO; companding before it is not reversible | independent segments limit packet-loss damage | JPL 42-156 pp. 1–3, Tables 1 and 4 (p. 6) | RMU |
| 3 | MER, lossless choice | – | – | LOCO preferred over ICER for lossless | both can be exact | **speed**: LOCO is "several times faster, with similar compression effectiveness" | JPL 42-156 p. 2 | RMU |
| 4 | MER-B Pancam, sol 3, six full frames | 8 bit (companded onboard from 12) | companding | ICER filter A, 4 stages, 20 segments, lossless | exact on the 8-bit samples | **size**: ICER 4.50 vs LOCO 4.53 bit/px on average. The LOCO figures were generated on Earth, not in flight | JPL 42-156 p. 3, Table 5 (p. 7) | RMU (ICER) / ground test (LOCO) |
| 5 | ICER design | images; tests on 12-bit Mars surface images | reversible integer wavelet, filters A–F and Q, floor rounding | context-modelled bit planes, 17 contexts, interleaved entropy coder | lossless only when **all** subband data are losslessly encoded; a prefix is lossy | segments are defined in the wavelet domain, so loss "bleeds" slightly over a segment border | JPL 42-155 p. 2, pp. 4–7 (filters, Eq. 1–3, Table 1), pp. 13–16, p. 26 | CAP |
| 6 | ICER lossless filter comparison | 12 bit | – | lossless, one segment | exact | filters B and C best (8.78 bit/px), A worst (8.86): a 0.9% spread | JPL 42-155 p. 13, Table 5 | CAP |
| 7 | MSL Curiosity Mastcam / MARDI | **8 bit** | sensor output → 8 bit by square-root lookup table. No Bayer interpolation in the lossless path | R, G and B samples separated into colour arrays; each predicted from the preceding sample of the same array; results concatenated | exact only for the companded 8-bit values | ~1.3–1.5:1 lossless; returned when science need and downlink allow | Malin et al. 2017 pp. 526–527 [22–23] | RMU |
| 8 | MSL Mastcam entropy stage | 8 bit | as 7 | "first-difference Huffman encoding" | as 7 | – | Bell et al. 2017 author manuscript p. 41 | RMU |
| 9 | Mars 2020 Mastcam-Z | normally 8 bit after 11→8 bit companding; 32 lookup tables exist | companding, horizontal subframing | "lossless predictive (Huffman-encoded)" as an alternative to JPEG | exact only after companding; lossy JPEG is common | ~1.7:1 lossless | Mastcam-Z SIS p. 3 [9], p. 4 [10], p. 12 [18] | RMU |
| 10 | CCSDS 121.0-B-3 (Aug 2020) | up to 32 bit | unit-delay predictor or application-specific | adaptive Rice: J ∈ {8,16,32,64}, split-sample k, second extension, zero-block, no-compression | exact | option ID per block; reference sample at most every 4096 blocks | 121.0-B-3 pp. 3-1–3-6, 4-1–4-3, 5-2 | STD |
| 11 | CCSDS 122.0-B-2 (Sept 2017) | ≤25 bit for the integer DWT | pad to multiples of 8; three-level 9/7 integer DWT; subband weights | bit-plane encoder | "only the Integer DWT supports strictly lossless compression"; needs every bit plane and no segment byte-limit truncation | width ≥17, height ≥17 | 122.0-B-2 p. 3-1 [17], pp. 3-2–3-6 [18–22], p. 3-10 [26]; 120.1-G-3 p. 3-8 [40] | STD |
| 12 | CCSDS 122.1-B-1 | multispectral | spectral transform before 122.0: identity, 5-level IWT, POT and others | 122.0 per transformed band | IWT stated reversible | side information needed for POT | 122.1-B-1 PDF pp. [25–28] | STD |
| 13 | CCSDS 123.0-B-2 incl. Cor. 1–3 | up to 32 bit | – | adaptive linear prediction over spatial and previous-band local differences; sample-adaptive, hybrid or block-adaptive coder | exact when quantizer fidelity is set to lossless | bounded weights, register size R | 123.0-B-2 pp. 4-2–4-10 [26–34] | STD |
| 14 | CCSDS lossless image comparison (ground tests) | 8–16 bit | – | 122.0-B-2, 121.0-B-3 (J=16, one-dimensional), JPEG-LS, JPEG 2000, SPIHT, ICER, 123.0-B-2 | exact | 8-bit averages in bit/px, strip mode: 122 3.82, 121 4.09, JPEG-LS 3.54; ICER frame mode 3.53 | 120.1-G-3 p. 5-6 [73], Table 5-2; settings pp. 5-3–5-4 | CAP |
| 15 | Spectral imagers (AVIRIS, CRISM, M3, …), ground tests | varies | – | 123.0 Issue 1 vs Issue 2 | exact | e.g. CRISM MSP 2.55→2.51, AVIRIS 16-bit raw 5.98→5.95 bit/sample | 120.2-G-2 p. 3-22 [45], Table 3-4 | CAP |
| 16 | Developer logs, tables and binaries | bytes | digit lanes, columns, previous-row context | aer variants | byte-exact | see `DECISION.md` | – | EXP |

## What the reports support, and what they do not

- **Why LOCO for exact recovery on MER.** Speed. The six published pairs differ by under 1% on
  average and ICER is the slightly *smaller* one, so size is not the reason (rows 3 and 4).
- **"Lossless" never means raw sensor values here.** On all three rovers a companding step can come
  first, and on Mastcam it is the normal path. Our comparisons on such data are exact for the 8-bit
  values and say nothing about the sensor's original 11- or 12-bit values.
- **The sources disagree on Mastcam's input depth.** Malin et al. (p. 526) say 12-bit images are
  converted to 8 bit. Bell et al. (p. 41) describe 11 bit (0–2047) to 8. Both are recorded.
- **No rover source read here names a CCSDS edition.** 120.1-G-3 (p. 5-3) says ICER is used by MER.
  Nothing read supports a claim that 121, 122 or 123 flew on a rover.
- The Lewis hyperspectral mission in 120.0-G-4 (p. 6-3) failed shortly after launch, and its
  figures are simulated from AVIRIS. It is not flight evidence.

## Access problems

| Item | Result |
|---|---|
| Publisher copy of 10.1002/2016EA000252 | HTTP 403. The eScholarship copy (qt32w4x6ch) was read instead |
| CCSDS 123.0-B-2 official test images and vectors (`cwe.ccsds.org/.../123.0-B-Info/TestData`, `/TestVectors-B2`) | **Unavailable.** Every URL redirects to a Microsoft sign-in page. No conformance test was possible; outstanding |
| CCSDS 122.0-B-2, 122.1-B-1, 123.0-B-2 at the plain file names | HTTP 404. Read from `122x0b2e1.pdf`, `122x1b1e1.pdf`, `123x0b2e2c3.pdf` |

There is no compliance, flight-qualification or endorsement claim anywhere in this directory.
