#!/bin/sh
# Builds the audit harnesses. usage: build.sh OUTDIR [extra CFLAGS...]   CC selects the compiler.
set -e
cd "$(dirname "$0")/.."
o=$1; shift; mkdir -p "$o"
inc="-std=c17 -Iinclude -Isrc -isystem third_party/xxhash"
lib="src/aer.c $(ls src/lz/*.c src/entropy/*.c)"
objs=
for f in $lib; do b=$o/$(echo "$f" | tr / _).o; ${CC:-cc} $inc -O2 "$@" -c "$f" -o "$b"; objs="$objs $b"; done
${CC:-cc} $inc -O2 "$@" -c audit/ref_shim.c -o "$o/ref_shim.o"
for t in audit/*.c; do
    n=$(basename "$t" .c); [ "$n" = ref_shim ] && continue
    ${CC:-cc} $inc -O2 -Wall -Wextra "$@" "$t" $objs "$o/ref_shim.o" -o "$o/$n"
done
