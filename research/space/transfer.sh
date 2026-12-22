#!/bin/bash
# transfer.sh LANES_BIN OUT NBYTES files... : complete bytes of each lane mode in front of zstd/xz; every transform inverted and compared
set -eu; export L=$1 O=$2 N=$3; shift 3; export T=$(mktemp -d)
one(){ n=$(basename "$1"); head -c "$N" "$1" > "$T/$n"; st=$("$L" stat < "$T/$n"); sz=$(stat -f %z "$T/$n")
 for m in 0 1 2 3 4 5 6; do "$L" enc $m < "$T/$n" > "$T/$n.$m"; "$L" dec < "$T/$n.$m" | cmp - "$T/$n"
  echo "$n,$sz,$st,$m,$(zstd -19 -qc "$T/$n.$m" | wc -c | tr -d ' '),$(xz -9e -c "$T/$n.$m" | wc -c | tr -d ' ')"; done > "$T/$n.csv"; rm "$T/$n" "$T/$n".[0-6]; }
export -f one; printf '%s\n' "$@" | xargs -P 2 -n 1 bash -c 'one "$1" || exit 255' _; cat "$T"/*.csv > "$O"; rm -r "$T"; wc -l "$O"
