#!/bin/sh
# size.sh NAME cm.c RATIO0,1,2,3 DIR: level 10 bytes per file with this cm.c, its mixed_cost scaled by the measured cycle ratios.
# Packs with the real planner, three files at a time, unpacks and compares. Writes $F/size.NAME.
F=${F:-/Users/bene/Compressed_AER/scratch/h}; n=$1; c=$2; r=$3; d=$4; T=$(mktemp -d "$F/size.XXXXXX")
awk -v r="$r" '/^static const uint16_t mixed_cost\[4\]/{split(r,q,","); gsub(/[^0-9,]/,"",$0); sub(/^[0-9]*4/,"",$0)
split($0,v,","); printf "static const uint16_t mixed_cost[4] = {%d, %d, %d, %d};\n",v[1]*q[1]+.5,v[2]*q[2]+.5,v[3]*q[3]+.5,v[4]*q[4]+.5; next} {print}' "$c" > "$T/cm.c"
grep '^static const uint16_t mixed_cost' "$T/cm.c" >&2
cc -std=c17 -O2 -w -Iinclude -Isrc -isystem third_party/xxhash src/aer.c src/cli.c src/lz/*.c "$T/cm.c" -o "$T/aerc" || exit 1
export T; ls -S "$d"/* | xargs -P 3 -n 1 sh -c 'b=$(basename "$1"); "$T/aerc" pack -L 10 -o "$T/$b.aer" "$1" && "$T/aerc" unpack < "$T/$b.aer" | cmp - "$1" && echo "$b $(stat -f %z "$T/$b.aer")"; rm -f "$T/$b.aer"' _ | sort > "$F/size.$n"
[ "$(wc -l < "$F/size.$n")" -eq "$(ls "$d" | wc -l)" ] || echo "FAILURES in $n"
awk -v n="$n" 'NR==FNR{a[$1]=$2;next}{t+=$2;u+=a[$1];d=100*($2/a[$1]-1);if(NR>1&&(w==""||d>m)){m=d;w=$1}} END{printf "%s %d bytes, %+.3f%% to main, worst file %s %+.2f%%\n",n,t,100*(t/u-1),w,m}' "$F/size.main" "$F/size.$n"
