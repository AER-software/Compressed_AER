#!/bin/bash
# drift.sh BIN_DIR files... > results/drift.csv : S5, reordered and missing fields, all decoded and compared by cm.
set -eu; B=$1; shift; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; echo "file,bytes,change,base,contexts_2098,generic_1792"
for f in "$@"; do n=$(basename "$f"); head -c 1048576 "$f" > "$T/none"; for m in swap drop shuffle; do "$B/stress" $m 1 < "$T/none" > "$T/$m"; done
  for m in none swap drop shuffle; do "$B/cm" -d 0,2098,1792 "$T/$m" | awk -F, -v n="$n" -v m=$m '{b=$2; s=s","$4} END{print n","b","m s}'; done; done
