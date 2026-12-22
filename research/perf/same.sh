#!/bin/sh
# same.sh BIN_A BIN_B DIR [prof args]: every file must give the same payload hash with both binaries (each run also decodes and compares).
F=${F:-/Users/bene/Compressed_AER/scratch/h}; a=$1; b=$2; d=$3; shift 3
for x in $a $b; do ls "$d"/* | xargs -P 3 -n 1 "$F/$x" -r 1 "$@" | grep ' hash .*' | grep -v '^TOTAL' | sort > "$F/same.$x"; done
if cmp -s "$F/same.$a" "$F/same.$b" && [ "$(wc -l < "$F/same.$a")" -eq "$(ls "$d" | wc -l)" ]; then echo "identical: $(wc -l < "$F/same.$a") files"; else echo DIFFERENT; diff "$F/same.$a" "$F/same.$b"; exit 1; fi
