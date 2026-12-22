# compressed-aer · Same-channel prediction lab

A C17 experiment inspired by the separation and predictive coding of color samples in [Curiosity’s Mastcam instrument description](https://doi.org/10.1002/2016EA000252). This is an analogy for developer data, with an independent byte transform and a Zstandard backend. There is no NASA code, spacecraft data, flight validation or CCSDS interoperability claim. The earlier lab remains separate.

## Test result

On a deterministic synthetic build log of 810,452 bytes the existing columns option produced 29,981 bytes with the mode byte. The predicted variant produced 29,835 bytes, a gain of 146 bytes (0.487%). The seven real system files still total 122,932 bytes with selection enabled. Prediction performed worse than ordinary columns on all seven. For the 262,144-byte pseudorandom input both versions used raw storage with a one-byte mode. The experiment adds encoding work. A production default would require a timing study and stronger evidence across independent projects.

prior.csv shows the previous candidates. results.csv includes the additional deltas_zstd19 column. Candidate numbers are Zstd 19 frame sizes. selected_with_tag includes one byte identifying the winner. The selection rule minimizes total bytes over the evaluated candidates including raw, so the worst-case size is input length plus one byte. This is a whole-file proof of concept without checksums, versioning, multi-file packaging or a streaming interface. Never use it to archive real work.

## How to reproduce

Use GCC or another C17 compiler on a POSIX host with libzstd headers and library. Original run used GCC 14.2 and libzstd 1.5.7. No binaries are shipped. This lab and the earlier one both contain a file named aer_probe.c. Extract them in separate directories.

```sh
cc -std=c17 -O2 -Wall -Wextra -Wpedantic aer_probe.c -lzstd -o probe
cc -std=c17 -O2 -Wall -Wextra -Wpedantic check_transforms.c -lzstd -o verify
./verify
mkdir -p inputs
./probe logs > inputs/logs
./probe random > inputs/random
./probe bench < inputs/logs
./probe pack < inputs/logs > trial.aer
./probe unpack < trial.aer > recovered
cmp inputs/logs recovered
```

The program accepts binary POSIX streams up to 4 MiB uncompressed. The bench row matches results.csv from input_bytes to libzstd. Compile check_transforms.c on its own as it includes the probe source. The seven other inputs were ordinary public system files. Reproduce on a matching distribution and compare fingerprints before comparing byte counts.

```sh
cp /usr/share/common-licenses/GPL-3 /usr/include/zlib.h /usr/include/zstd.h inputs/
cp /usr/share/iso-codes/json/iso_3166-1.json /usr/share/mime/globs2 inputs/
cp /usr/share/zoneinfo/zone.tab /usr/share/zoneinfo/tzdata.zi inputs/
sha256sum -c inputs.sha256
```

## Inversion argument

Replace every ASCII digit, including zero, by an ASCII zero marker. All other bytes are unchanged. Each LF starts the digit ordinal again at zero. Digit positions use buckets 0 through 63 with all additional positions grouped into 63. Keep one previous digit per bucket, initialized to numeric zero at the beginning of each file. For digit x with previous digit p, store ASCII '0' plus (x + 10 − p) mod 10, update p to x, and append these codes in encounter order within each bucket. The final stream is the skeleton followed by the buckets in ascending order.

If n bytes contain d digits, the transformed length is n+d. Each scanned skeleton byte consumes one position from the front. Each zero marker additionally reserves one position from the tail. After i skeleton bytes and j markers, n−i+d−j positions remain. The count is positive for i<n and reaches zero at n. The decoder now knows the boundary and the exact marker pattern. Counts derived from that pattern reconstruct the same bucket offsets. Every update inverts the residue by adding p modulo 10. Induction on occurrences in each bucket proves state agreement and exact reconstruction. This argument concerns valid encoder output. It does not imply corruption detection.

## Checks run

- All nine files passed an encode, separate decode and byte comparison. Every candidate also undergoes an in-process round trip.
- 2,015,539 strings, all lengths 0–8 over NUL, ASCII zero, ASCII nine, A, LF and 0xff, passed all seven transform paths. That is 14,108,773 transform checks, not full archives.
- AddressSanitizer and UndefinedBehaviorSanitizer passed for the exhaustive transform suite, the generated log and a long digit-run case. Leak checking was disabled due to host limitations. The linked libzstd was not instrumented.
- Real rover data, full codec fuzzing, timing, independent Rice and Huffman implementations and standards tests are future work in the accompanying goal.
