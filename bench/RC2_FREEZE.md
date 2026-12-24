# RC2 freeze and trial plan

Candidate: tag `rc2-candidate5`. Candidate 4 failed step 1 of the audit (audit/RC2-candidate4.md: wrong content at the 64 MiB border of level 10, a defect that candidate 3 has too; frames above the default memory limit; quadratic time
on chosen content; two small ones); holdout3 was not opened for it. All five are repaired, each but the counters with a test. Candidate 3 was judged on holdout2 (audit/RC2.md): C1, C2 and C3 missed. Changes since: LZA blocks are read ahead by lasting threads (src/pack.c, src/aer.c), a new match
index (src/lza/index.c), a repaired and faster settling parser (src/lza/parse.c), BWT whenever the sample is smaller. The format is the same, and candidates 3 to 5 read each other's files; the bytes of
level 12, and of level 10 where it uses LZA blocks, differ. After the tag nothing in src, include, reference, tests, Makefile or FORMAT.md changes; if something must, holdout3 is lost.

Expected, written before the trial: C1 met on both corpora (-2.8% on general; on holdout3 between -5% and 0%); **C2 missed**, by 30 to 80%; **C3 missed**, by a factor of 1.8 to 2.5; C4 and C5 as before.

**Primary configuration for C1 to C3: `aerc pack -L 12`, `aerc unpack`** (all processors, no other option). `-L 10` is judged for C4 and C5. The two are different settings: no single
one is claimed to meet C1 to C5.

The auditor works from a clone of the tag, writes only below `audit/` and `bench/results/raw/holdout3/`, and changes no criterion.

1. Build; `make test`, `make test-reference`, `make test-math`; own checks of damaged input, thread counts and limits, before unsealing.
2. Only then open `SEALED_HOLDOUT3/data` (mode 000), compare all hashes with manifests/holdout3.csv, note the time. It is opened once.
3. Sizes and round trips, one run: aerc-10 (also decoded once with default threads and limits), aerc-12, xz-9e, xz-lc4-d128m, gzip-6, zstd-19, brotli-11, bzip3-b48, bsc-b48-e2, kanzi-l7, 7z-ppmd-o8-m192, openzl-serial, openzl-lz-trained, libaec-8, libaec-16.
   Untyped use of OpenZL and libaec is not what they are made for; manifests/numeric.csv has the typed comparison (R19). libaec's tool pads the last block of odd lengths: compare the prefix.
4. Time: `bench/session.sh` with at least 5 alternating runs of aerc-12, aerc-12-T1, gzip-6, libdeflate-6, pdeflate-6 (bench/codecs_rc2.txt), on general and on holdout3. Load noted.
   Wall and strict reading side by side; below 10% difference "not separable".
5. C4: aerc-10 on the RC1 holdout against xz-lc4-d64m, and on val against 5,656,368 bytes. C5: aerc-10 on general, decode CPU against 36.0 s and 67,361,665 bytes.
6. C7: peak RSS per row from the same tables.
7. A verdict per criterion: met, missed, not separable or not measured, with the number and the command. Numbers that disagree with the documents are listed.
