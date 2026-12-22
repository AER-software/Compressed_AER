#!/bin/sh
# build.sh NAME [cm.c path] [flags...]: profiler binary $F/NAME from the given cm.c (default: this checkout's).
F=${F:-/Users/bene/Compressed_AER/scratch/h}; n=$1; c=${2:-src/entropy/cm.c}; shift; [ $# -gt 0 ] && shift
exec cc -std=c17 -O2 -g -DXXH_INLINE_ALL "$@" -DCM_C="\"$(cd "$(dirname "$c")" && pwd)/$(basename "$c")\"" -Iinclude -Isrc -isystem third_party/xxhash research/perf/prof.c -o "$F/$n"
