# Lab reproduction (S0)

Command: `bash bench/lab.sh /Users/bene/Compressed_AER/scratch/b/lab` (exit 0). Raw output:

```
2015539 strings, 7 transforms each, 14108773 checks passed
2015539 strings, 7 transforms each, 14108773 checks passed
logs,810452,55424,47076,52713,53894,66503,29980,29834,29835,deltas,1.5.7
expected logs,810452,55424,47076,52713,53894,66503,29980,29834,29835,deltas,1.5.7
logs roundtrip ok,    29835 bytes
inputs/logs: OK
logs gzip9/bzip2_9/xz9e    94909    63369    46828
expected gzip9,bzip2_9,xz9e: logs,94783,63369,46820
random,262144,262159,263128,262159,262159,262159,263125,263122,262145,raw,1.5.7
expected random,262144,262159,263128,262159,262159,262159,263125,263122,262145,raw,1.5.7
random roundtrip ok,   262145 bytes
inputs/random: OK
random gzip9/bzip2_9/xz9e   262242   263735   262224
expected gzip9,bzip2_9,xz9e: random,262202,263735,262216
exit=0
```

## Differences from the recorded lab

- Every Zstd-backed column, the selector choice, both input fingerprints, the round trips and the
  14,108,773 transform checks reproduce exactly (Apple clang 21 / arm64 instead of GCC 14.2).
  The exhaustive suite also passes under ASan+UBSan (libzstd itself is not instrumented).
- gzip -9 differs (logs 94,909 vs 94,783; random 262,242 vs 262,202): Apple gzip 479 links the system
  zlib, the original used GNU gzip. Not a lab defect.
- xz -9e differs by exactly 8 bytes on both files: xz >= 5.6 defaults to multi-threaded mode, whose
  block header records the sizes. `xz -T1 -9e` gives the original 46,820 and 262,216.
  The benchmark therefore always passes `-T1`.
- bzip2 -9 is identical.

## Absent inputs

macOS has no counterpart for five of the seven Debian files at the paths the lab names (GPL-3, globs2,
iso_3166-1.json, and the Debian zlib.h / zstd.h copies). `/usr/share/zoneinfo/tzdata.zi` exists but its
SHA-256 differs (5914dfd1… vs af5c1d3b…), so it was **not** used. `/usr/share/zoneinfo/zone.tab` happens to be
byte-identical to the recorded fingerprint (7cc78ea1…), so that row could be checked: see below. The other six
rows in lab/results.csv remain historical and unreproduced. Nothing was substituted.

zone.tab check (`./probe bench < inputs/zone.tab`, exit 0): `18813,8867,8256,10274,11503,12686,8176,8223,8177,columns,1.5.7`
— identical to lab/results.csv. xz -T1 -9e 7,916 and bzip2 -9 7,825 match prior.csv; Apple gzip -9n gives 9,159 (match).
