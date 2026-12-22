#!/bin/bash
# trialgate.sh LANES_BIN files... : S6 trial gate. Compress the first 64 KiB of every mode with zstd -3, keep the smallest.
set -eu; L=$1; shift; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
for f in "$@"; do head -c 65536 "$f" > $T/x; best=0 bs=; for m in 0 1 2 3 4 5 6; do s=$("$L" enc $m < $T/x | zstd -3 -qc | wc -c | tr -d ' '); if [ -z "$bs" ] || [ $s -lt $bs ]; then best=$m bs=$s; fi; done
 echo "$(basename "$f"),$best"; done
