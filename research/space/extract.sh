#!/bin/bash
# extract.sh SPACE_BIN DATA_DIR TABLE OUT_DIR : canonical samples + shapes.csv (name,w,h,bands,bits,mosaic,flight_bits_per_px,source)
set -eu; export LC_ALL=C
S=$1 D=$2 T=$3 O=$4; mkdir -p "$O"; : > "$O/shapes.csv"
lab(){ tr '\r' '\n' < "$1" | LC_ALL=C grep -aE "^ *$2 +=" | $3 -1 | sed 's/.*= *//;s/[^0-9.].*//'; }
for f in "$D"/mastcam/*/*.DAT; do b=$(basename "$f" .DAT); l=${f%.DAT}.LBL
  w=$(lab "$l" LINE_SAMPLES head) h=$(lab "$l" LINES head)
  "$S" mastcam "$f" "$T" "$w" "$h" "$O/$b.raw"
  fl=$(awk -v n="$(stat -f %z "$f")" -v p=$((w*h)) 'BEGIN{printf "%.4f",8*n/p}')
  echo "$b,$w,$h,1,8,1,$fl,flight file incl. 64-byte header" >> "$O/shapes.csv"; done
for f in "$D"/mer/*/*.img; do b=$(basename "$f" .img)
  rb=$(lab "$f" RECORD_BYTES head) im=$(lab "$f" '\^IMAGE' head); w=$(lab "$f" LINE_SAMPLES head)
  w=1024 h=1024; bits=$(tr '\r' '\n' < "$f" | LC_ALL=C grep -a 'SAMPLE_BIT_MASK' | head -1 | sed 's/.*2#//;s/#.*//;s/^0*//' | awk '{print length($1)}')
  "$S" be16 "$f" $((rb*(im-1))) $w $h 1 bsq "$bits" "$O/$b.raw"
  echo "$b,$w,$h,1,$bits,0,$(tr '\r' '\n' < "$f" | LC_ALL=C grep -aE '^ *INST_CMPRS_RATE ' | tail -1 | tr -dc '0-9.'),label INST_CMPRS_RATE" >> "$O/shapes.csv"; done
for f in "$D"/crism/*/*.img; do b=$(basename "$f" .img); l=${f%.img}.lbl
  w=$(lab "$l" LINE_SAMPLES head) h=$(lab "$l" LINES head) z=$(lab "$l" BANDS head)
  for bits in 12 14 16; do "$S" be16 "$f" 0 $w $h $z bil $bits "$O/$b.raw" 2>/dev/null && break; done
  echo "$b,$w,$h,$z,$bits,0,,uncompressed per label" >> "$O/shapes.csv"; done
cat "$O/shapes.csv"
