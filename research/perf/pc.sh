#!/bin/sh
# pc.sh BIN FILE [N]: samples a decode loop for 4 s; prints the N hottest addresses of the hot function with context.
F=${F:-/Users/bene/Compressed_AER/scratch/h}; T=$F/pc.$$.trace
xcrun xctrace record --template 'Time Profiler' --output "$T" --time-limit 4s --launch -- "$F/$1" -r 1 -d "$2" >/dev/null 2>&1
xcrun xctrace export --input "$T" --xpath '/trace-toc/run/data/table[@schema="time-profile"]' > "$F/pc.$1.xml" 2>/dev/null
cc -std=c17 -O2 "$(dirname "$0")/pcs.c" -o "$F/pcs" && exec "$F/pcs" hot "$F/pc.$1.xml" "$F/$1" "${3:-60}" "${4:-src/entropy/cm.c}"
