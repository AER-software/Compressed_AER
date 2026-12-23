#!/bin/sh
# budget.sh DIR BIN COSTS: decodes every file as the planner sets it, one at a time; measured cycles over the
# contract, 10 s per 100 MiB + 0.25 s at 3.2 GHz = 305 n + 8e8. The planner itself aims at 300 n + 6e8.
F=${F:-/Users/bene/Compressed_AER/scratch/h}
for f in "$1"/*; do "$F/$2" -L -r 1 -B "$3" "$f"; done | awk -v c="$3" '{b=$6/(305.2*$2+8e8); printf "%s m%d t%d %.2f; ",$1,$7,$8,b; z+=$3; if(b>1)o++; if(b>m)m=b} END{printf "\n%s: %d bytes, over contract %d of %d, worst %.2f\n",c,z,o,NR,m}'
