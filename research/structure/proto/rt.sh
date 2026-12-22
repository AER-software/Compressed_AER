#!/bin/sh
# rt.sh BIN TMPPREFIX FILE [options]: encode, decode, compare, print encoder statistics
b=$1; t=$2; f=$3; shift 3
perl -e 'alarm shift; exec @ARGV' 100 $b c "$f" $t.g "$@" 2> $t.log || { echo "ENC FAIL $f"; cat $t.log; exit 1; }
perl -e 'alarm shift; exec @ARGV' 100 $b d $t.g $t.o 2>> $t.log && cmp "$f" $t.o || { echo "RT FAIL $f"; exit 1; }
echo "== $(basename "$f") $*"; cat $t.log
