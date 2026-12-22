#!/bin/sh
# ab.sh "BIN..." ROUNDS [prof args] files...: interleaved single runs; prints the minimum decode cost per mixed byte and per byte.
F=${F:-/Users/bene/Compressed_AER/scratch/h}; b=$1; r=$2; shift 2
i=0; while [ $i -lt $r ]; do for x in $b; do "$F/$x" -r 1 "$@" | awk -v x=$x '/^TOTAL/{print x,$6,$8,$NF,$4} /decode cycles/{split($0,a,": ");n=$NF;sub(")","",n);print x,"ins",n}'; done; i=$((i+1)); done |
awk '$2=="ins"{i[$1]=$3;next} {if(!($1 in c)||$2<c[$1])c[$1]=$2; if(!($1 in m)||$3<m[$1])m[$1]=$3; if($3>M[$1])M[$1]=$3; h[$1]=$4;z[$1]=$5; if(!s[$1]++)o[++k]=$1}
END{for(j=1;j<=k;j++){x=o[j];printf "%-14s cyc/B %7.1f  per mixed byte min %5d max %5d  ins(last file) %5d  bytes %d %s\n",x,c[x],m[x],M[x],i[x],z[x],h[x]}}'
