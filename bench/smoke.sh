#!/bin/sh
# Quick size and speed check on this repository's own files: smoke.sh AERC. Not evidence for any claim.
set -eu
A=$1
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cat src/*.c src/*/*.c include/*.h > "$D/source"
cat bench/results/raw/val/*.csv > "$D/table"
cat ./*.md proofs/*.md > "$D/text"
for f in source table text; do
    for L in 1 9 10 11; do printf 'L%-3s' $L; "$A" bench -L $L "$D/$f"; done
    for t in "xz -9e" "zstd -19"; do
        command -v ${t%% *} > /dev/null && printf '%s: %s bytes\n' "$t" "$($t -c "$D/$f" 2>/dev/null | wc -c | tr -d ' ')"
    done
done
