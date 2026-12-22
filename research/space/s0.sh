#!/bin/bash
# S0: rebuild lab/ unchanged and reproduce its generated fixtures. usage: s0.sh SCRATCH_DIR
set -eu
L=$(cd "$(dirname "$0")/../../lab" && pwd); mkdir -p "$1/inputs"; cd "$1"
F="-std=c17 -O2 -Wall -Wextra -Wpedantic -Werror -I/opt/homebrew/include -L/opt/homebrew/lib"
cc $F "$L/aer_probe.c" -lzstd -o probe & cc $F "$L/check_transforms.c" -lzstd -o verify &
cc $F -g -fsanitize=address,undefined "$L/check_transforms.c" -lzstd -o verify_san & wait
./probe logs > inputs/logs; ./probe random > inputs/random
grep -E ' inputs/(logs|random)$' "$L/inputs.sha256" | shasum -a 256 -c
./verify & v=$!; ./verify_san & s=$!; wait $v; wait $s
for f in logs random; do
  got=$(./probe bench < inputs/$f); want=$(grep "^$f," "$L/results.csv" | cut -d, -f2-)
  ./probe pack < inputs/$f > $f.aer; ./probe unpack < $f.aer | cmp - inputs/$f
  echo "$f $got"; [ "$got" = "$want" ] && echo "$f matches lab/results.csv; round trip exact"
done
