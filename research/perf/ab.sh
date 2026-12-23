#!/bin/sh
# ab.sh "BIN..." ROUNDS [prof args] files...: interleaved single runs, a new process each (page placement moves results by 10%).
# Prints minimum, median and maximum decode cost per mixed byte (flagged bytes taken as 60 cycles) and per byte.
F=${F:-/Users/bene/Compressed_AER/scratch/h}; b=$1; r=$2; shift 2
i=0; while [ $i -lt $r ]; do for x in $b; do [ -x "$F/$x" ] && "$F/$x" -r 1 "$@" | awk -v x=$x '/^TOTAL/{t=$6; m=$8; h=$NF; z=$4} /decode cycles/{n=$NF; sub(/\)/,"",n)} END{print x,t,m,h,z,n}'; done; i=$((i+1)); done |
sort -k1,1 -k3,3n | awk 'function out(){printf "%-12s per mixed byte min %5d med %5d max %5d | cyc/B min %6.1f | ins %5d | %d %s\n",p,a[1],a[int((n+1)/2)],a[n],c,i,z,h}
$1!=p{if(n)out(); n=0; c=1e9; p=$1} {a[++n]=$3; if($2<c)c=$2; h=$4; z=$5; i=$6} END{out()}'
