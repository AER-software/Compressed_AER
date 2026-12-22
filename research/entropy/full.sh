#!/bin/bash
# full.sh LABEL DIR [-D...]: encode + decode + compare every file, 3 at a time; prints bytes against the best rival.
# Rival sizes come from $F/base3.txt ("file tool bytes"), or $RIV.
F=${F:-/Users/bene/Compressed_AER/scratch/f}; L=$1; D=$2; shift 2
cc -std=c17 -O2 -DAER_CM_TUNE -DNOACCT=1 "$@" -Iinclude -Isrc research/entropy/cmtest.c src/entropy/cm.c -o $F/bin.$L || exit 1
ls -S $D/* | tr -d '\r' | xargs -P3 -n1 $F/bin.$L -m ${M:-1} -t ${THR:-242} ${BUD:+-B $BUD} > $F/full.$L; [ $(grep -c dcyc $F/full.$L) = $(ls $D | wc -l) ] || echo "FAILURES: $(grep -v dcyc $F/full.$L)"
awk 'NR==FNR{if($3>0){if(!($1 in m)||$3<m[$1]){m[$1]=$3;w[$1]=$2}; s[$2]+=$3}next}
{for(i=4;i<=NF;i++){split($i,q,"=");v[q[1]]=q[2]} N+=$2;t+=$3;r+=m[$1];C+=v["dcyc"]*$2
printf "%-18s %9d %8d best=%7d %-6s %+6.2f%% dcyc=%-5d coded=%.3f\n",$1,$2,$3,m[$1],w[$1],m[$1]?100*($3/m[$1]-1):0,v["dcyc"],v["coded"]}
END{printf "TOTAL %d -> %d, oracle rival %d, dcyc=%.0f;",N,t,r,C/N; for(k in s)printf " %s=%d",k,s[k]; print ""}' ${RIV:-$F/base3.txt} $F/full.$L
