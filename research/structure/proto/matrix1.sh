#!/bin/sh
# matrix1.sh BIN TMP FILE... -> csv file,variant,bytes,initial_part,encode_s  (round trip checked by rt.sh)
b=$1; t=$2; shift 2
for f in "$@"; do for o in "-a0 -r0" "-a0" "-r0" ""; do
  m=${f%.tar}; m=$(basename "$m"); v0=$(ls "$(dirname "$t")"/p*/"$m".v0 2>/dev/null | tail -1); k=; [ -n "$v0" ] && k="-b $(stat -f%z "$v0")"
  sh rt.sh $b $t "$f" $o $k > $t.txt || { cat $t.txt; continue; }
  cp $t.txt "$(dirname "$t")/res/ts-$m$(echo "$o" | tr -d ' ').txt"
  awk -v n="$m" -v o="${o:-full}" '/^in /{print n","o","$4","$6","$12}' $t.txt; done; done
