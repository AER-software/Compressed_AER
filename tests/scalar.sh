#!/bin/sh
# Builds without vector instructions must write the same frames. usage: scalar.sh AERC AERC_SCALAR
set -eu
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
S=$(cd "$(dirname "$0")/.." && pwd)
cat "$S"/src/*.c "$S"/src/*/*.c "$S"/FORMAT.md > "$D/text"
head -c 700000 "$1" > "$D/program"
i=0; while [ $i -lt 20000 ]; do echo "2026-12-22T10:00:$((i % 60)) INFO worker=$((i % 7)) step=$i ok"; i=$((i + 1)); done > "$D/log"
for f in text program log; do for L in 9 10 11 12; do
    "$1" pack -L $L "$D/$f" > "$D/a"; "$2" pack -L $L "$D/$f" > "$D/b"
    cmp "$D/a" "$D/b" || { echo "FAIL scalar: $f level $L"; exit 1; }
    "$2" unpack "$D/a" | cmp - "$D/$f" || { echo "FAIL scalar: decoding $f level $L"; exit 1; }
done; done
echo "scalar: ok"
