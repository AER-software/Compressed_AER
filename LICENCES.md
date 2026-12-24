# Licence inventory

Copyright 2026 Alecsandru-Benedict Cîndea. The project is licensed under the Apache License 2.0; the full text is in LICENSE. Third-party code keeps its own licence, listed below.

## Shipped in the library, CLI and reference decoder

| Component | Where | Licence |
|---|---|---|
| Project code | src/, include/, reference/, examples/ | Apache-2.0 |
| xxHash (header only) | third_party/xxhash | BSD-2-Clause, text included; hash in third_party/xxhash/SHA256 |

The reference decoder does not use xxHash; it has its own XXH64. No other third-party code is linked or copied. Ideas taken from public papers and
documents (LZ77, canonical Huffman, logistic mixing, state maps, MED) are described with their sources in proofs/ and research/.

## Used only to measure (not in this repository)

`references.csv` lists each tool with version, source hash and licence. GPL and LGPL tools ran as separate programs; none of their code is here.

## Test data (not in this repository)

`manifests/*.csv` has a `licence` column per file. Public CI logs carry no explicit licence and were used locally only. Loghub logs are
CC-BY-4.0. PDS products are listed in research/space/data/manifest.csv. Test vectors in tests/ and research/space/vectors are our own
output on generated input.
