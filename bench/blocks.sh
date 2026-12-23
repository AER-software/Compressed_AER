#!/bin/bash
# blocks.sh CLONE WORK OUT SET MANIFEST DATADIR [SET MANIFEST DATADIR]: N (30) decode timing blocks, level 10 against xz.
# Each block runs both codecs on every set, in a random order (SEED). Uses audit/final.sh for archives and timing.
# WORK/bin/bench and WORK/refs/bin/aerc must exist. Never run it on a holdout: development data only.
set -eu; HERE=$(cd "$(dirname "$0")" && pwd); R=$1 W=$2 O=$3; shift 3; F=$HERE/../audit/final.sh; mkdir -p "$O"
grep -E '^(aerc-10|xz-lc4-d64m)\|' "$HERE/../audit/codecs_final.txt" > "$W/ab.txt"; sed '1!G;h;$!d' "$W/ab.txt" > "$W/ba.txt"
export CODECS=$W/ab.txt; sh "$F" size "$R" "$W" "$O/size" "$@"; sh "$F" keep "$R" "$W" "$O/size" "$@"
RANDOM=${SEED:-30}
for i in $(seq "${N:-30}"); do o=ab; [ $((RANDOM % 2)) = 0 ] && o=ba
  rm -rf "$W/one"; MAXWAIT=0 ROUNDS=1 CODECS=$W/$o.txt sh "$F" time "$R" "$W" "$W/one" "$@" > /dev/null
  for f in "$W"/one/time/*.csv; do s=$(basename "$f"); [ -s "$O/$s" ] || head -1 "$f" > "$O/$s"; sed "1d;s/^1:/$i:/" "$f" >> "$O/$s"; done
  echo "$i $o $(sysctl -n vm.loadavg)" >> "$O/order.txt"; done
