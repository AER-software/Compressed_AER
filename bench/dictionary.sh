#!/bin/bash
# Trained dictionary (sections 2 and 6): zstd --train on small-train only, applied to small-val. Every file is decoded and compared.
# usage: bench/dictionary.sh CORPUSDIR WORKDIR > bench/results/dictionary.csv
set -euo pipefail; C=$1 W=$2; mkdir -p "$W"
echo 'level,dict_bytes,files,plain,with_dict,charged_once,plain_le4k,with_dict_le4k'
for d in 16384 112640 1048576; do
  zstd -q -f --train "$C"/small-train/* --maxdict=$d -o "$W/dict" 2>/dev/null; k=$(stat -f %z "$W/dict")
  for L in 19 22; do n=0 a=0 b=0 sa=0 sb=0
    for f in "$C"/small-val/*; do
      zstd -q -f --ultra --single-thread -$L "$f" -o "$W/p"; zstd -q -f --ultra --single-thread -$L -D "$W/dict" "$f" -o "$W/d"
      zstd -q -dc "$W/p" | cmp - "$f"; zstd -q -dc -D "$W/dict" "$W/d" | cmp - "$f"
      x=$(stat -f %z "$W/p") y=$(stat -f %z "$W/d"); n=$((n+1)) a=$((a+x)) b=$((b+y)); if [ "$(stat -f %z "$f")" -le 4096 ]; then sa=$((sa+x)) sb=$((sb+y)); fi
    done; echo "$L,$k,$n,$a,$b,$((b+k)),$sa,$sb"
  done
done
