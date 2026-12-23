#!/bin/sh
# fit.sh BIN [prof args]: least-squares cycles per flagged and mixed byte (relative error weighted) over $F/cut, thresholds 242 and 160.
F=${F:-/Users/bene/Compressed_AER/scratch/h}; x=$1; shift
for t in 242 160; do ls "$F"/cut/* | xargs -P ${P:-2} -n 6 "$F/$x" -L -r ${R:-1} -t $t "$@"; done |
awk '{w=1/$6;f=$4*w;m=$5*w;ff+=f*f;mm+=m*m;fm+=f*m;f1+=f;m1+=m;F[NR]=$4;M[NR]=$5;C[NR]=$6;z+=$3}
END{d=ff*mm-fm*fm;a=(f1*mm-m1*fm)/d;b=(m1*ff-f1*fm)/d;for(i=1;i<=NR;i++){e=(a*F[i]+b*M[i])/C[i]-1;s+=e*e;if(e<lo)lo=e;if(e>hi)hi=e}
printf "flagged %.0f mixed %.0f cycles; fit error rms %.1f%% range %+.0f%%..%+.0f%% over %d runs; bytes %d\n",a,b,100*sqrt(s/NR),100*lo,100*hi,NR,z}'
