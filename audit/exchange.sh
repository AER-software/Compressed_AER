#!/bin/sh
# Archives of two builds must be identical, and each must decode the other's. usage: exchange.sh AERC1 AERC2 DIR FILE...
a=$1 b=$2 d=$3; shift 3; mkdir -p "$d"; n=0 bad=0
for f in "$@"; do for l in 0 1 4 6 9 10 11; do
    rm -f "$d"/x.*
    "$a" pack -L $l -o "$d/x.a" "$f" && "$b" pack -L $l -o "$d/x.b" "$f" && cmp "$d/x.a" "$d/x.b" &&
    "$b" unpack < "$d/x.a" | cmp - "$f" && "$a" unpack < "$d/x.b" | cmp - "$f" || { echo "FAIL $f level $l"; bad=$((bad+1)); }
    n=$((n+1))
done; done
echo "$n exchanges, $bad failures"; [ $bad = 0 ]
