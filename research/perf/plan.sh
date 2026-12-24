#!/bin/sh
# plan.sh DIR "BIN COSTS"...: bytes of DIR when the level 10 planner uses COSTS (f,c0,c1,c2,c3 decode cycles per flagged/mixed byte; 0 = model absent).
# Sizes only (exact, no timing); four files at a time. The last columns count files by model and the mean threshold.
F=${F:-/Users/bene/Compressed_AER/scratch/h}; d=$1; shift
for v in "$@"; do set -- $v
ls -S "$d"/* | xargs -P 4 -n 1 "$F/$1" -L -e -r 1 -B "$2" | awk -v n="$1 $2" '{z+=$3;m[$7]++;t+=$8;mx+=$5;N+=$2} END{printf "%-46s %9d bytes, mixed %.3f, models",n,z,mx/N; for(i=0;i<4;i++)printf " %d",m[i]; printf ", mean thr %.0f\n",t/NR}'; done
