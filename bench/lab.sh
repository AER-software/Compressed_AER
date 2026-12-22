#!/bin/bash
# Reproduce lab/ into a scratch dir: bench/lab.sh <new-empty-scratch-dir>
set -euo pipefail
L=$(cd "$(dirname "$0")/../lab" && pwd); mkdir -p "$1/inputs"; cd "$1"
F=(-std=c17 -O2 -Wall -Wextra -Wpedantic -I/opt/homebrew/include -L/opt/homebrew/lib)
cc "${F[@]}" "$L/aer_probe.c" -lzstd -o probe
cc "${F[@]}" "$L/check_transforms.c" -lzstd -o verify
cc "${F[@]}" -g -fsanitize=address,undefined "$L/check_transforms.c" -lzstd -o verify_san
./verify; ./verify_san
for k in logs random; do
  ./probe $k > inputs/$k
  echo "$k,$(./probe bench < inputs/$k)"
  grep "^$k," "$L/results.csv" | sed 's/^/expected /'
  ./probe pack < inputs/$k > $k.aer; ./probe unpack < $k.aer > $k.out
  cmp inputs/$k $k.out && echo "$k roundtrip ok, $(wc -c < $k.aer) bytes"
  grep "inputs/$k\$" "$L/inputs.sha256" | shasum -a 256 -c
  echo "$k gzip9/bzip2_9/xz9e $(gzip -9n < inputs/$k | wc -c) $(bzip2 -9 < inputs/$k | wc -c) $(xz -9e < inputs/$k | wc -c)"
  grep "^$k," "$L/prior.csv" | cut -d, -f1,12-14 | sed 's/^/expected gzip9,bzip2_9,xz9e: /'
done
