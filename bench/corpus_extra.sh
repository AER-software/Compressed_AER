#!/bin/bash
# Derived and descriptive sets: small (1 KiB-1 MiB messages), solid (concatenation), general (public corpora).
H=$(cd "$(dirname "$0")" && pwd); SCRATCH=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}; C=$SCRATCH/corpus; M=$H/../manifests
row() { printf '"%s","%s","%s",%s,"%s","%s","%s","%s","%s","%s"\n' "$1" "$2" "$3" "$(stat -f %z "$4")" "$(shasum -a 256 "$4" | cut -d' ' -f1)" "$5" "$6" "$7" "$8" "$9"; }
head='file,family,split,bytes,sha256,project,ref,licence,url,command'
for s in train val; do
  mkdir -p "$C/small-$s" "$C/solid"; echo "$head" > "$M/small-$s.csv"
  tail -n +2 "$M/$s.csv" | tr -d '"' | while IFS=, read -r f fam _ n _ proj _; do
    i=0; for k in 1 4 16 64 256 1024; do
      sz=$((k * 1024)); [ "$n" -gt $((sz * 2)) ] || continue
      off=$(((n - sz) / 7 * (1 + i % 6))); i=$((i + 1)); o="$C/small-$s/$f.$k"K
      [ -s "$o" ] || tail -c +$((off + 1)) "$C/$s/$f" | head -c "$sz" > "$o"
      row "$f.${k}K" "$fam" "small-$s" "$o" "$proj" "bytes $off+$sz of $s/$f" "see $s.csv" "" "tail -c +$((off + 1)) | head -c $sz" >> "$M/small-$s.csv"
    done
  done
  [ -s "$C/solid/$s.solid" ] || (cd "$C/$s" && LC_ALL=C; cat $(ls | sort)) > "$C/solid/$s.solid"
  { echo "$head"; row "$s.solid" solid "solid-$s" "$C/solid/$s.solid" "$s" "all $s items" "see $s.csv" "" "cat in C-locale name order"; } > "$M/solid-$s.csv"
done
D=$SCRATCH/dl/general; mkdir -p "$D" "$C/general"
get() { [ -s "$D/$1" ] || curl -sSfL -m 500 -o "$D/$1" "$2" || echo "FAIL $1" >&2; }
get silesia.zip https://sun.aei.polsl.pl/~sdeor/corpus/silesia.zip & get cantrbry.zip https://www.data-compression.info/files/corpora/canterburycorpus.zip & get enwik8.zip https://mattmahoney.net/dc/enwik8.zip & wait
[ -s "$C/general/cant-alice29.txt" ] || { tar -xf "$D/silesia.zip" -C "$C/general"; mkdir -p "$D/c"; tar -xf "$D/cantrbry.zip" -C "$D/c"; for f in $(cd "$D/c" && find . -type f); do cp "$D/c/$f" "$C/general/cant-${f##*/}"; done; tar -xf "$D/enwik8.zip" -C "$C/general"; }
echo "$head" > "$M/general.csv"
for f in $(ls "$C/general"); do case $f in enwik8) p=enwik8 l='CC BY-SA (Wikipedia)' u=https://mattmahoney.net/dc/enwik8.zip;; cant-*) p=canterbury l='public research corpus' u=https://www.data-compression.info/files/corpora/canterburycorpus.zip;; *) p=silesia l='public research corpus' u=https://sun.aei.polsl.pl/~sdeor/corpus/silesia.zip;; esac
  row "$f" "$p" general "$C/general/$f" "$p/$f" descriptive-only "$l" "$u" unpack; done >> "$M/general.csv"
