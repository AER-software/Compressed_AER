#!/bin/bash
# lanes.sh LANES_BIN FILE : each line is "mode input_hex output_hex"; checks both directions
set -eu; n=0
while read -r m i o; do [ "$(xxd -r -p <<< "$i" | "$1" enc "$m" | xxd -p | tr -d '\n')" = "$o" ]; [ "$(xxd -r -p <<< "$o" | "$1" dec | xxd -p | tr -d '\n')" = "$i" ]; n=$((n+1)); done < "$2"
[ $n -gt 0 ]; echo "lanes vectors: $n matched"
