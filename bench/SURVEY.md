# Reference survey: designs in our own words, predictions, tests

Predictions P1–P10 were written after seeing the dev-smoke table (12.6 MB, a subset of train) and **before** looking at any full
train, val, small or solid result, and before any zopfli / lpaq8 / paq8px run. The commit that adds this file precedes the results.
"Smaller/larger" always refers to complete compressed files.

## Designs

- **Deflate (gzip, libdeflate, zopfli).** LZ77 in a 32 KiB window, then two Huffman tables per block. Compressors differ only in the
  parse: gzip is lazy, libdeflate-12 iterates a minimum-cost path, zopfli iterates longer. The window is the ceiling: no parse can see
  the previous snapshot of a file.
- **LZ4.** Byte-aligned tokens, 64 KiB offsets, no entropy coder. Reference for decode speed only.
- **Zstandard.** LZ with window up to 128 MiB at level 22, three repeat offsets, Huffman literals and three FSE (tANS) sequence streams,
  tables sent per ~128 KiB block. Tables are static inside a block and literals see no context, which is the price of its decode speed.
- **Brotli.** LZ plus a built-in dictionary of common words with word transforms, and context maps that choose a Huffman table per literal
  from the previous two bytes. Static tables; the parse at quality 11 is a two-pass shortest path.
- **LZMA (xz, 7-Zip).** LZ with binary-tree match finder and near-optimal parse, every decision coded by an adaptive binary range coder
  whose probabilities depend on a 12-state history, position bits and `lc` high bits of the previous byte; after a match, literals are
  coded against the byte at the repeat distance. The adaptivity removes table cost; decode is bit-serial.
- **PPMd var.H (7-Zip).** Order-N context tree over bytes with escape estimation (SEE) and a range coder. No explicit matches: a long
  repeat costs a small amount per byte forever. Symmetric time and memory; the model restarts when memory is exhausted.
- **BWT family (bzip2, bzip3, bsc).** Sorts all contexts of a block, then codes a locally homogeneous stream: bzip2 with MTF+Huffman and
  900 kB blocks, bzip3 with LZP + BWT + a small context-mixing coder, bsc with LZP + BWT + quantised local frequency coding (QLFC).
  Sees unbounded context but only in one direction and only inside a block. Decoder memory is about 5x the block.
- **Kanzi.** Selectable chain: text/dictionary and executable transforms, then ROLZ, BWT or none, then ANS, FPAQ, CM or TPAQ. Levels 8–9 are
  TPAQ, a PAQ-style bitwise mixer with large hash tables.
- **ZPAQ.** Levels 3–5 choose per block among BWT/LZ77 plus an indirect-context model chain (ICM/ISSE) and mixers; the decoder program is in the
  archive. Adds content-defined deduplication at about 64 KiB fragments in front.
- **PAQ class (lpaq8, paq8px, cmix).** Bitwise prediction from many hashed contexts, logistic mixing by online-trained networks, SSE stages.
  Decoder repeats the encoder's work, so speed is symmetric and slow.

## Predictions

| # | Claim | Test |
|---|---|---|
| P1 | LZMA tuning (`lc=4,pb=0,nice=273`) saves 0.5–1.5% against xz -9e on train and on val; 128 MiB vs 64 MiB dictionary changes nothing per file | totals |
| P2 | Brotli-11's dictionary matters only for short inputs: it beats xz-lc4 by ≥2% on files ≤ 64 KiB in both small sets, and loses to xz-lc4 on the logs family in train and val | small, logs |
| P3 | zstd -22 is 5–10% larger than xz -9e on train and val, with at most half the decode CPU | totals |
| P4 | PPMd o16 beats xz -9e by ≥10% on logs but loses by ≥10% on repo-snapshots, in both splits (no match model for long repeats) | families |
| P5 | BWT (bzip3-b48) beats xz -9e by ≥10% on logs and loses by ≥5% on repo-snapshots, in both splits | families |
| P6 | kanzi-l8 is within 6% of zpaq-m5 in total with ≥5x less CPU, and is never archive-eligible | totals |
| P7 | zpaq-m5 is the smallest of bench/codecs.txt in every family of train and val | families |
| P8 | `--long=27/30` changes zstd -22 by <0.1% per file and on solid inputs (its window is already 128 MiB) | totals, solid |
| P9 | Deflate cannot see earlier snapshots: libdeflate-12 is ≥2x xz -9e on repo-snapshots; zopfli is within 1.5% of libdeflate-12 on dev-smoke | families |
| P10 | On dev-smoke paq8px -5 is ≥8% smaller than zpaq-m5; lpaq8 lands between zpaq-m4 and xz-lc4 | dev-smoke |
