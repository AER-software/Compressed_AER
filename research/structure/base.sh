#!/bin/sh
# usage: base.sh TMPFILE FILE...  -> csv: file,method,bytes,encode_s ; every line is round-trip checked
t=$1; shift
now() { perl -MTime::HiRes=time -e 'print time'; }
run() { # name file compress-cmd / decompress-cmd
  s=$(now); $3 < "$2" > "$t" || { echo "FAIL,$1,$2"; return; }; e=$(now)
  $4 < "$t" | cmp - "$2" || { echo "FAIL,$1,$2"; return; }
  echo "$(basename "$2"),$1,$(stat -f%z "$t"),$(echo "$e-$s" | bc)"
}
for f in "$@"; do
  run zstd22 "$f" "zstd -22 --ultra --long=27 -T1 -q -c" "zstd -dcq --long=27"
  run xz9e "$f" "xz -T1 -q -c --lzma2=preset=9e,dict=128MiB" "xz -dcq"
done
