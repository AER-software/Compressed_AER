#!/bin/bash
# baselines.sh SPACE_BIN RAW_DIR NAME : sample-exact external baselines for one scene, all verified.
# CSV: name,layout,tool,bytes. General compressors get +8 bytes for the shape; image formats carry their own.
set -eu; S=$1 R=$2 N=$3; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
IFS=, read -r _ w h z b m _ < <(grep "^$N," "$R/shapes.csv"); H=$((h*z)); bps=$((b>8?2:1))
one(){ # layout rawfile width height
  local l=$1 f=$2 W=$3 G=$4 d=$bps a pf t
  gen(){ local tool=$1; shift; "$@" < "$f" > "$T/z"; case $tool in zstd*) zstd -dcq "$T/z";; *) xz -dc "$T/z";; esac | cmp - "$f"; echo "$N,$l,$tool,$(( $(stat -f %z "$T/z") + 8 ))"; }
  gen "zstd-19" zstd -19 -qc; gen "xz-9e" xz -9e -c
  [ "$l" = mosaic ] && d=$((2*bps))
  if [ $bps = 2 ]; then a=lc=0,lp=1,pb=1; else a=lc=0,pb=0; fi
  gen "xz delta tuned" xz -c --delta=dist=$d --lzma2=preset=9e,$a
  "$S" pgm "$f" "$W" "$G" "$b" "$T/i.pgm"
  cjxl -d 0 -e 7 --num_threads=1 --quiet "$T/i.pgm" "$T/i.jxl" 2>/dev/null; djxl --quiet "$T/i.jxl" "$T/o.pgm" 2>/dev/null; cmp "$T/i.pgm" "$T/o.pgm"; echo "$N,$l,JPEG XL e7,$(stat -f %z "$T/i.jxl")"
  opj_compress -i "$T/i.pgm" -o "$T/i.jp2" >/dev/null 2>&1; opj_decompress -i "$T/i.jp2" -o "$T/p.pgm" >/dev/null 2>&1
  tail -c $((W*G*bps)) "$T/p.pgm" | cmp - <(tail -c $((W*G*bps)) "$T/i.pgm"); echo "$N,$l,JPEG 2000,$(stat -f %z "$T/i.jp2")"
  pf=gray; [ $bps = 2 ] && pf=gray16le
  ffmpeg -nostdin -v error -y -f rawvideo -pix_fmt $pf -s "${W}x$G" -i "$f" -frames:v 1 -c:v jpegls -pix_fmt $pf "$T/i.jls"
  ffmpeg -nostdin -v error -y -i "$T/i.jls" -f rawvideo -pix_fmt $pf "$T/o.raw"; cmp "$T/o.raw" "$f"; echo "$N,$l,JPEG-LS (ffmpeg),$(stat -f %z "$T/i.jls")"
}
if [ "$m" = 1 ]; then one mosaic "$R/$N.raw" "$w" "$H"; "$S" planes "$R/$N.raw" "$w" "$H" "$b" "$T/p.raw"; one planes "$T/p.raw" $((w/2)) $((2*H))
else one image "$R/$N.raw" "$w" "$H"; fi
