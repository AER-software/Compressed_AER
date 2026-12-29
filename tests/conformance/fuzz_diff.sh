#!/bin/sh
# usage: fuzz_diff.sh AERC FUZZ_DIFF ITERATIONS     frames of every block type, damaged, through both decoders
set -eu
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
S=$(cd "$(dirname "$0")/../.." && pwd)
head -c 40000 "$S/FORMAT.md" > "$D/text"
head -c 60000 "$S/src/aer.c" > "$D/coded"
head -c 40000 "$1" > "$D/program"
head -c 9000 "$S/src/aer.c" > "$D/source"
# few words in random order: becomes a BWT block at level 12
awk 'BEGIN { split("the of and a in is it you that he was for on are with as his they be at one have this from or had by hot word but what", w, " ")
    x = 5; for (i = 0; i < 6000; i++) { x = (x * 16807) % 2147483647; printf "%s%s", w[1 + int(x / 65536) % 30], i % 11 ? " " : ".\n" } }' > "$D/words"
for f in text program source words coded; do for L in 9 10 12; do "$1" pack -L $L -b 16384 "$D/$f" > "$D/$f.$L"; done; done
"$1" pack -L 12 -w 14 "$D/program" > "$D/program.chunks"
"$2" "$3" 1 "$D"/*.*
