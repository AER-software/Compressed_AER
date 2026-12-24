#!/bin/bash
# openzl_trained.sh PROFILE IN OUT    trains OpenZL on the file itself for at most two minutes, then compresses it (its built-in "train-inline" has no time limit)
set -eu; Z=${BENCH_BIN:?}/zli; D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; mkdir "$D/s"; cp "$2" "$D/s/x"
"$Z" train -p "$1" --max-time-secs 120 -f -o "$D/c" "$D/s" > /dev/null 2>&1; "$Z" compress -c "$D/c" -f -o "$3" "$2" > /dev/null 2>&1
