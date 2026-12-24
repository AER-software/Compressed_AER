#!/bin/sh
# usage: fuzz_diff.sh AERC FUZZ_DIFF ITERATIONS     frames of every block type, damaged, through both decoders
set -eu
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
S=$(cd "$(dirname "$0")/../.." && pwd)
head -c 30000 "$S/FORMAT.md" > "$D/text"
head -c 40000 "$1" > "$D/program"
head -c 9000 "$S/src/aer.c" > "$D/source"
for f in text program source; do for L in 9 10 12; do "$1" pack -L $L -b 16384 "$D/$f" > "$D/$f.$L"; done; done
"$1" pack -L 12 -w 14 "$D/program" > "$D/program.chunks"
"$2" "$3" 1 "$D"/*.*
