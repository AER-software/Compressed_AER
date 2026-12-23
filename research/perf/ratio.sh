#!/bin/sh
# ratio.sh MAIN "VARIANT..." ROUNDS [prof args] files...: decode cycles of each variant over MAIN run right before it; median and quartiles.
F=${F:-/Users/bene/Compressed_AER/scratch/h}; m=$1; vs=$2; r=$3; shift 3
i=0; while [ $i -lt "$r" ]; do for v in $vs; do
a=$("$F/$m" -L -r 1 "$@" | awk '{s+=$6}END{print s}'); "$F/$v" -L -r 1 "$@" | awk -v a="$a" -v v="$v" '{s+=$6;z+=$3}END{print v,s/a,z}'; done; i=$((i+1)); done |
sort -k1,1 -k2,2n | awk 'function o(){printf "%-12s ratio %.3f [%.3f, %.3f] of %d, bytes %d\n",p,a[int((n+1)/2)],a[int((n+3)/4)],a[int((3*n+1)/4)],n,z} $1!=p{if(n)o();n=0;p=$1}{a[++n]=$2;z=$3}END{o()}'
