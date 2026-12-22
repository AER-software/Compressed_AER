#!/bin/bash
# screen.sh OUT NBYTES MASKS "extra cm flags" files... ; at most 2 processes; fails if any file fails
set -eu -o pipefail
O=$1; export N=$2 M=$3 X=$4 T=$(mktemp -d) CM=${CM:?set CM to the cm binary}; shift 4
printf '%s\n' "$@" | xargs -P 2 -n 1 bash -c '$CM $X -n $N $M "$1" > "$T/$(basename "$1").csv"' _
[ "$(ls $T/*.csv | wc -l)" -eq $# ]; cat $T/*.csv > "$O"; [ -s "$O" ]; rm -r "$T"; wc -l "$O"
