# RC2 freeze and trial plan

Candidate: tag `rc2-candidate6`. Candidate 5 was judged on holdout3 (audit/RC2-candidate5.md): C1, C4, C5 and C6 met, C2 and C3 missed. Afterwards a crash was found that the audit had not: level 10 with more than five
threads overflows the stack on long repeats of random content (candidates 3 and 5 shown, 4 has the same code). Changes since: ties in the suffix sorter end by prefix doubling, which bounds the recursion (src/bwt/sort.c, R46,
R47); level 12 samples four places and codes small inputs both ways (src/pack.c, R45, R47); a one-pass match index and a parser on flat arrays (src/lza/index.c, src/lza/parse.c, R42, R49); the start positions of the inverse
transform are found in parallel (src/bwt/bwt.c, R50); a new test, tests/sort.c. The format and the bytes of level 10 are the same; the bytes of level 12 differ. After the tag nothing in src, include, reference, tests,
Makefile or FORMAT.md changes; if something must, holdout4 is lost.

Expected, written before the trial: C1 met on general (-2.8%), open on holdout4 (between -3% and +1%; it was -0.14% on holdout3, now development data); **C2 open**: within 10% of gzip -6 on wall time, so probably
"not separable", and missed by a wide margin on the strict reading; **C3 missed**, by a factor of 1.5 to 1.9; C4 and C5 as before.

**Primary configuration for C1 to C3: `aerc pack -L 12`, `aerc unpack`** (all processors, no other option). `-L 10` is judged for C4 and C5. The two are different settings: no single
one is claimed to meet C1 to C5.

The auditor works from a clone of the tag, writes only below `audit/` and `bench/results/raw/holdout4/`, and changes no criterion.

1. Build; `make test`, `make test-reference`, `make test-math`; own checks of damaged input, thread counts and limits, before unsealing.
2. Only then open `SEALED_HOLDOUT4/data` (mode 000), compare all hashes with manifests/holdout4.csv, note the time. It is opened once.
3. Sizes and round trips, one run: aerc-10 (also decoded once with default threads and limits), aerc-12, xz-9e, xz-lc4-d128m, gzip-6, zstd-19, brotli-11, bzip3-b48, bsc-b48-e2, kanzi-l7, 7z-ppmd-o8-m192, openzl-serial, openzl-lz-trained, libaec-8, libaec-16.
   Untyped use of OpenZL and libaec is not what they are made for; manifests/numeric.csv has the typed comparison (R19). libaec's tool pads the last block of odd lengths: compare the prefix.
4. Time: `bench/session.sh` with at least 5 alternating runs of aerc-12, aerc-12-T1, gzip-6, libdeflate-6, pdeflate-6 (bench/codecs_rc2.txt), on general and on holdout4. Load noted.
   Wall and strict reading side by side; below 10% difference "not separable".
5. C4: aerc-10 on the RC1 holdout against xz-lc4-d64m, and on val against 5,656,368 bytes. C5: aerc-10 on general, decode CPU against 36.0 s and 67,361,665 bytes.
6. C7: peak RSS per row from the same tables.
7. A verdict per criterion: met, missed, not separable or not measured, with the number and the command. Numbers that disagree with the documents are listed.
