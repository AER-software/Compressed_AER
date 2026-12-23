#!/bin/bash
# Measure bench/INTERACTIONS.md, one job at a time: nice -n 20 taskpolicy -b bash bench/interactions.sh
set -eu; H=$(cd "$(dirname "$0")" && pwd); cd "$H/.."; X=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}; S=$X/corpus/dev-smoke
mkdir -p "$X/refs/bin-ix" "$X/ix"; ln -sf "$X"/refs/bin/* "$X/refs/bin-ix/"; [ -x "$X/refs/bin-ix/aerc" ] || cp build/aerc "$X/refs/bin-ix/aerc"
export BENCH_BIN=$X/refs/bin-ix
cc -std=c17 -O2 -w bench/dedupe.c -o "$X/bin/dedupe"; cc -std=c17 -O2 -w research/space/lanes.c -o "$X/bin/lanes"
D=$X/bin/dedupe L=$X/bin/lanes
enc() { case $1 in none) cat;; d*+dig) "$D" enc "$(echo "$1" | tr -dc 0-9)" | "$L" enc 6;; d*[0-9]) "$D" enc "${1#d}";; dig) "$L" enc 6;; lane) "$L" enc 2;; esac; }
dec() { case $1 in none) cat;; d*+dig) "$L" dec | "$D" dec;; d*[0-9]) "$D" dec;; dig|lane) "$L" dec;; esac; }
for t in none d512 d48 dig lane d512+dig d48+dig; do
  mkdir -p "$X/ix/$t"; m=$X/ix/$t.csv; head -1 manifests/dev-smoke.csv > "$m"
  while IFS=, read -r f fam sp n sha proj _; do f=${f//\"/}
    enc $t < "$S/$f" > "$X/ix/$t/$f"; dec $t < "$X/ix/$t/$f" | cmp - "$S/$f"
    echo "$f,$fam,$t,$(stat -f %z "$X/ix/$t/$f"),-,$proj" >> "$m"
  done < <(tail -n +2 manifests/dev-smoke.csv)
  bash bench/run.sh "$m" "$X/ix/$t" "$X/raw/ix/$t" bench/codecs_interact.txt 1
done
bash bench/run.sh "$X/ix/none.csv" "$X/ix/none" "$X/raw/ix/grid" bench/codecs_kanzi_grid.txt 1
