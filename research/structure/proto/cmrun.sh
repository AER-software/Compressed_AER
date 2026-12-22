#!/bin/sh
# cmrun.sh BIN TMP "OPTIONS" FILE... -> csv: file,options,bytes,cm-bytes,cpu_s ; round trip checked
b=$1; t=$2; o=$3; shift 3
for f in "$@"; do sh rt.sh $b $t "$f" $o > $t.txt || { cat $t.txt; continue; }
 awk -v n="$(basename "$f")" -v o="$o" '/^in /{print n","o","$4","$12","$14}' $t.txt; done
