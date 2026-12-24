#!/bin/bash
# Measure bench/OPERATIONS.md, one job at a time: nice -n 20 taskpolicy -b bash bench/operations.sh
# ONLY=access repeats only the random access table; AERC and OPSDIR select another codec binary and work directory.
set -eu; H=$(cd "$(dirname "$0")" && pwd); cd "$H/.."; X=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}; V=$X/corpus/val; O=${OPSDIR:-$X/ops}; R=bench/results/ops
A=${AERC:-$X/refs/bin-ix/aerc} OPS=$O/ops; mkdir -p "$O" "$R"
cc -std=c17 -O2 -Wall -Wextra -Wpedantic -Iinclude -isystem third_party/xxhash bench/ops.c build/libaer.a -o "$OPS"
FILES="caddy.tar hpc.log hermes.jsonl" XZ="--lzma2=preset=9e,lc=4,pb=0,dict=64MiB,nice=273"
if [ "${ONLY:-}" != access ]; then
# time to first byte, streaming decoders, median of 9
echo 'file,codec,first_byte_s,total_wall_s,cpu_s,bytes' > "$R/first.csv"
for f in $FILES; do
  for L in 1 9 10 11; do [ -s "$O/$f.L$L" ] || "$A" pack -L $L -o "$O/$f.L$L" "$V/$f"; echo "$f,aerc-$L,$("$OPS" first 9 "$O/$f.L$L" "$A" unpack)" >> "$R/first.csv"; done
  [ -s "$O/$f.xz" ] || xz -T1 -c $XZ < "$V/$f" > "$O/$f.xz"; echo "$f,xz-lc4-d64m,$("$OPS" first 9 "$O/$f.xz" xz -T1 -dc)" >> "$R/first.csv"
  [ -s "$O/$f.zst" ] || zstd --single-thread -19 -q -o "$O/$f.zst" "$V/$f"; echo "$f,zstd-19,$("$OPS" first 9 "$O/$f.zst" zstd -dc -q)" >> "$R/first.csv"
  [ -s "$O/$f.br" ] || brotli -q 11 -w 24 -o "$O/$f.br" "$V/$f"; echo "$f,brotli-11,$("$OPS" first 9 "$O/$f.br" brotli -dc)" >> "$R/first.csv"
done
fi
# random access: independent blocks. Every aerc run list is checked by decoding 20 runs alone.
echo 'file,codec,block,groups,raw,compressed,read_bytes_per_byte_4k,decoded_bytes_per_byte_4k,read_bytes_per_byte_64k,decoded_bytes_per_byte_64k' > "$R/access.csv"
cost() { echo "$1,$2,$3,$("$OPS" access 4096 10000 < "$O/index"),$("$OPS" access 65536 10000 < "$O/index" | cut -d, -f4,5)" >> "$R/access.csv"; }
for f in $FILES; do for b in 65536 262144 1048576 4194304; do
  for L in 9 10; do z=$O/$f.L$L.b$b; [ -s "$z" ] || "$A" pack -L $L -b $b -r 1 -o "$z" "$V/$f"; "$A" unpack < "$z" | cmp - "$V/$f"; "$OPS" slice "$z" "$V/$f" 20; "$OPS" index "$z" > "$O/index"; cost $f aerc-$L $b; done
  z=$O/$f.b$b.xz; [ -s "$z" ] || xz -T1 --block-size=$b -c $XZ < "$V/$f" > "$z"; xz -T1 -dc "$z" | cmp - "$V/$f"; xz --robot -lvv "$z" | awk '$1=="block"{print $8,$7}' > "$O/index"; cost $f xz-lc4-d64m $b
  rm -rf "$O/chunks"; mkdir "$O/chunks"; split -a 4 -b $b "$V/$f" "$O/chunks/c"; : > "$O/index"; : > "$O/frames.zst"
  for c in "$O"/chunks/c*; do zstd --single-thread -19 -q -c "$c" > "$O/one.zst"; echo "$(stat -f %z "$c") $(stat -f %z "$O/one.zst")" >> "$O/index"; cat "$O/one.zst" >> "$O/frames.zst"; done
  zstd -dcq "$O/frames.zst" | cmp - "$V/$f"; cost $f zstd-19 $b
done; done
[ "${ONLY:-}" = access ] && exit 0
BENCH_BIN=$X/refs/bin-ix bash bench/run.sh manifests/val.csv "$V" "$X/raw/ops-val" bench/codecs_ops.txt 1
echo OPSDONE
