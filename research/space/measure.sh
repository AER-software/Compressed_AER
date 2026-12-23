#!/bin/bash
# measure.sh BIN_DIR RAW_DIR > results/resources.csv : resource figures of every scene, one process per method, sequential.
# Rows "xz16": the baseline with the same access and more integrity: xz -9e with one block per segment, index and CRC32.
set -eu; B=$1 R=$2; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
echo "name,bits,method,segments,bytes,enc_cycles_per_sample,dec_cycles_per_sample,first_block_us,first_block_samples,seek_bytes,seek_samples,peak_rss_kib"
while IFS=, read -r n w h z b m _; do
  for t in loco1 loco16 rice wavelet; do "$B/measure" "$n" "$R/$n.raw" "$w" "$h" "$z" "$b" "$m" $t; done
  if [ "$z" -gt 1 ]; then "$B/measure" "$n" "$R/$n.raw" "$w" "$h" "$z" "$b" "$m" interband; fi
  f=$R/$n.raw W=$w H=$h Z=$z; if [ "$m" = 1 ]; then "$B/space" planes "$f" "$w" "$h" "$b" "$T/p" > /dev/null; f=$T/p W=$((w/2)) H=$((h/2)) Z=4; fi
  s=$((W*((H+15)/16))); xz -9e --check=crc32 --block-size=$((s*(b>8?2:1))) -T1 -c "$f" > "$T/x"; xz -dc "$T/x" | cmp - "$f"
  read -r c mx < <(xz --robot -lvv "$T/x" | awk '$1=="block"{n++; if($7>m)m=$7} END{print n,m}')
  echo "$n,$b,xz16,$c,$(wc -c < "$T/x" | tr -d ' '),,,,,$mx,$s,"
done < "$R/shapes.csv"
