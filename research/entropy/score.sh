#!/bin/bash
# score.sh LABEL [-DNAME=v ...]: build a variant and total the tuning set (encode only).
# DEC=1 also decodes and verifies; SET=dir picks the files. Prints per-file bytes, total, cycles per byte.
F=${F:-/Users/bene/Compressed_AER/scratch/f}; L=$1; shift; SET=${SET:-$F/tune}; E=-e; [ -n "$DEC" ] && E=
cc -std=c17 -O2 -DAER_CM_TUNE -DNOACCT=${NOACCT:-1} "$@" -Iinclude -Isrc research/entropy/cmtest.c src/entropy/cm.c -o $F/bin.$L || exit 1
$F/bin.$L $E -m ${M:-1} -t ${THR:-242} ${BUD:+-B $BUD} $SET/* > $F/out.$L || { echo "$L FAILED"; tail -1 $F/out.$L; exit 1; }
awk -v L="$L" '{for(i=4;i<=NF;i++){split($i,q,"=");v[q[1]]=q[2]} n+=$2;t+=$3;c+=v["ecyc"]*$2;k+=v["eins"]*$2;d+=v["coded"]*$2;fb+=v["pipc"]*$2/1e4;dc+=v["dcyc"]*$2;s=s" "$3}
END{printf "%-14s %8d  cyc=%-5.0f ins=%-5.0f dcyc=%-5.0f coded=%.3f cyc/cm=%-5.0f pipc=%d%% |%s\n",L,t,c/n,k/n,dc/n,d/n,c/(d>0?d:1),fb*1e6/n,s}' $F/out.$L
