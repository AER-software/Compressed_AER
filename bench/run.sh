#!/bin/bash
# bash bench/run.sh MANIFEST DATADIR OUTDIR [CODECS] [JOBS]
# One bench process per codec, JOBS (default 3) at a time, each codec single-threaded. Finished codecs are skipped.
set -u; H=$(cd "$(dirname "$0")" && pwd); X=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}
M=$1 D=$2 O=$3 C=${4:-$H/codecs.txt} J=${5:-3}; mkdir -p "$O" "$X/bin"; export BENCH_BIN=${BENCH_BIN:-$X/refs/bin}
[ -x "$X/bin/bench" ] && [ "$X/bin/bench" -nt "$H/bench.c" ] || cc -std=c17 -O2 -Wall -Wextra -Wpedantic "$H/bench.c" -o "$X/bin/bench" || exit 2
[ -x "$X/bin/agg" ] && [ "$X/bin/agg" -nt "$H/agg.c" ] || cc -std=c17 -O2 -Wall -Wextra -Wpedantic "$H/agg.c" -o "$X/bin/agg" || exit 2
one() { n=$1; [ -s "$O/$n.csv" ] && exit 0; W=$(mktemp -d "$X/work/run.XXXXXX"); "$X/bin/bench" "$C" "$M" "$D" "$W" "$O/$n.part" "$n"; r=$?; rmdir "$W"; [ $r -le 1 ] && mv "$O/$n.part" "$O/$n.csv"; echo "$n exit=$r"; }
export -f one; export O C M D X; mkdir -p "$X/work"
grep -v '^#' "$C" | cut -d'|' -f1 | xargs -n 1 -P "$J" -I{} bash -c 'one {}'
