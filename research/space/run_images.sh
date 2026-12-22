#!/bin/bash
# run_images.sh BIN_DIR RAW_DIR OUT_DIR : every scene, ours + external baselines + context mixer. 2 processes.
set -eu; export B=$1 R=$2 O=$3 HERE=$(cd "$(dirname "$0")" && pwd); mkdir -p "$O/img"
one(){ n=$1; IFS=, read -r _ w h z b m _ < <(grep "^$n," "$R/shapes.csv"); bps=$((b>8?2:1)); s=$((bps*(m+1))) r=$((w*bps*(m+1)))
  "$B/space" bench "$n" "$R/$n.raw" "$w" "$h" "$z" "$b" "$m" > "$O/img/$n.ours"
  bash "$HERE/baselines.sh" "$B/space" "$R" "$n" > "$O/img/$n.base"
  "$B/cm3" -d -w $r -s $s 0,64,128,192 "$R/$n.raw" > "$O/img/$n.cm"; }
export -f one
cut -d, -f1 "$R/shapes.csv" | xargs -P 2 -n 1 bash -c 'one "$1" || { echo "FAILED $1"; exit 255; }' _
cat "$O"/img/*.ours > "$O/images-ours.csv"; cat "$O"/img/*.base > "$O/images-base.csv"; cat "$O"/img/*.cm > "$O/images-cm.csv"; wc -l "$O"/images-*.csv
