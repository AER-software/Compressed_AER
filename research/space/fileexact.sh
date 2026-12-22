#!/bin/bash
# fileexact.sh SPACE DATA RAW OURS_CSV : every original byte (label, header, tail) counted. One method per family, fixed in advance.
set -eu; export LC_ALL=C; S=$1 D=$2 R=$3 C=$4; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; sz(){ wc -c < "$1" | tr -d ' '; }
echo "file,original_bytes,zstd19,xz9e,split_ours"
get(){ awk -F, -v n="$1" -v g="$2" -v p="$3" -v e="$4" '$1==n&&$4==g&&$5==p&&$7==e{print $8;exit}' "$C"; }
rest(){ xz -9e -c "$1" | wc -c | tr -d ' '; }
# Reassembly check: header + byte-swapped (and for CRISM re-interleaved) canonical samples must equal the original file.
# Mastcam streams are re-encoded and compared inside `space mastcam`.
swab(){ /usr/bin/python3 -I -c 'import sys,array
f,r,o,w,h,z=sys.argv[1],sys.argv[2],*map(int,sys.argv[3:]); f=open(f,"rb").read(); r=open(r,"rb").read(); n=w*h*z
x=array.array("H",r if len(r)==2*n else bytes(b for v in r for b in (v,0))); y=array.array("H")
for l in range(h):
  for b in range(z): y.extend(x[(b*h+l)*w:(b*h+l+1)*w])
y.byteswap(); assert f[:o]+y.tobytes()+f[o+2*n:]==f' "$@"; }
for f in $(ls "$D"/mer/*/*.img "$D"/crism/*/*.img "$D"/mastcam/*/*.DAT); do b=$(basename "$f"); b=${b%.*}; IFS=, read -r _ w h z bits _ < <(grep "^$b," "$R/shapes.csv")
  case $f in
  *mer*) o=$(($(sz "$f")-2*w*h)); head -c $o "$f" > $T/h; "$S" be16 "$f" $o $w $h 1 bsq $bits $T/r >/dev/null; cmp $T/r "$R/$b.raw"; swab "$f" "$R/$b.raw" $o $w $h 1; cp "$f" $T/a; m=$(get $b image med golomb+ctx+bias);;
  *crism*) n=$((2*w*h*z)); swab "$f" "$R/$b.raw" 0 $w $h $z; tail -c +$((n+1)) "$f" > $T/h; cat "${f%.img}.lbl" >> $T/h; cat "$f" "${f%.img}.lbl" > $T/a; m=$(get $b bands "interband P=3 O=13 column" golomb+ctx);;
  *) { head -c 64 "$f"; tail -c 64 "$f"; } > $T/h; cat "${f%.DAT}.LBL" >> $T/h; cat "$f" "${f%.DAT}.LBL" > $T/a; m=$(get $b "colour planes" med golomb+ctx+bias);;
  esac
  echo "$b,$(sz $T/a),$(zstd -19 -qc $T/a | wc -c | tr -d ' '),$(rest $T/a),$((m+$(rest $T/h)+16))"; done
