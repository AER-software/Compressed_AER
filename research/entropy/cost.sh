#!/bin/bash
# cost.sh LABEL...: least-squares decode cost per flagged and per mixed byte, from full.sh outputs.
F=${F:-/Users/bene/Compressed_AER/scratch/f}
for l in "$@"; do awk -v L=$l '{for(i=4;i<=NF;i++){split($i,q,"=");v[q[1]]=q[2]} c=v["coded"];n=$2;N+=n;T+=$3;C+=c*n; for(k=1;k<=3;k++){y=(k==1?v["dcyc"]:k==2?v["dins"]:v["dec"]); A[k]+=n*y; f[k]+=n*(1-c)*y; m[k]+=n*c*y} ff+=n*(1-c)^2; cc+=n*c*c; fc+=n*c*(1-c)} END{d=ff*cc-fc*fc; printf "%-9s %d mixed=%.3f avg: %.0f cyc %.0f ins %.0f ns |",L,T,C/N,A[1]/N,A[2]/N,A[3]/N; split("cyc ins ns",nm," "); for(k=1;k<=3;k++) printf " %s flag=%.0f mix=%.0f",nm[k],(f[k]*cc-m[k]*fc)/d,(m[k]*ff-f[k]*fc)/d; print ""}' $F/full.$l; done
