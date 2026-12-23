#!/bin/bash
# prof.sh FILE [args]: PC profile by source line of an encode + decode run.
F=${F:-/Users/bene/Compressed_AER/scratch/f}; f=$1; shift
cc -std=c17 -O2 -g -DAER_CM_TUNE -DNOACCT=1 -Iinclude -Isrc research/entropy/cmtest.c src/entropy/cm.c -o $F/prof || exit 1
[ -d $F/t.trace ] && mv $F/t.trace $F/old.$$.trace
xcrun xctrace record --template 'Time Profiler' --output $F/t.trace --time-limit 30s --launch -- $F/prof "$@" $f >/dev/null 2>&1
xcrun xctrace export --input $F/t.trace --xpath '/trace-toc/run/data/table[@schema="time-profile"]' > $F/t.xml 2>/dev/null
cc -std=c17 -O2 research/perf/pcs.c -o $F/pcs && $F/pcs lines $F/t.xml $F/prof | while read pc loc; do l=${loc#cm.c:}; case $loc in cm.c:[0-9]*) echo "$pc $l: $(sed -n ${l}p src/entropy/cm.c 2>/dev/null | sed 's/^ *//' | cut -c1-105)";; *) echo "$pc $loc" | cut -c1-400;; esac; done
