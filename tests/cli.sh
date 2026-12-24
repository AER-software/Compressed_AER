#!/bin/sh
# CLI behaviour: round trips, no overwrite, no leftovers, clean failures. usage: cli.sh AERC
set -eu
A=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
SRC=$(cd "$(dirname "$0")/.." && pwd)
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cd "$D"
die() { echo "FAIL cli: $*"; exit 1; }
refuse() { if "$@" >/dev/null 2>err; then die "expected failure: $*"; fi; }

: > empty
printf '\000\377\r\n\000bin' > bin
yes 'the same line again' 2>/dev/null | head -n 20000 > rep
head -c 200000 /dev/urandom > random
cp "$SRC/src/aer.c" source
i=0; while [ $i -lt 3000 ]; do echo "2026-12-22T10:00:$((i % 60)) INFO worker=$((i % 7)) step=$i ok"; i=$((i + 1)); done > log
for f in empty bin rep random source log; do
    for L in 0 1 9 10 11 12; do
        "$A" pack -L $L -o $f.$L.aer $f
        "$A" test $f.$L.aer
        "$A" list $f.$L.aer > /dev/null
        "$A" unpack -o $f.$L.out $f.$L.aer
        cmp $f $f.$L.out
        "$A" pack -L $L < $f | "$A" unpack | cmp - $f
    done
done
[ "$(wc -c < log.9.aer)" -lt $(($(wc -c < log) / 4)) ] || die "log did not compress"
[ "$(wc -c < random.9.aer)" -le 200100 ] || die "random expanded"

long=$(printf '%0250d' 0); "$A" pack -o "$long" log; "$A" test "$long"
echo keep > dest
refuse "$A" pack -o dest log;             [ "$(cat dest)" = keep ] || die overwrite
refuse "$A" unpack -o dest log.9.aer;     [ "$(cat dest)" = keep ] || die overwrite
ln -s nowhere dangling
refuse "$A" pack -o dangling log;         [ ! -e nowhere ] || die "followed a symlink"
head -c 500 log.9.aer > cut
refuse "$A" unpack -o cut.out cut;        grep -q TRUNCATED err || die "truncation"; [ ! -e cut.out ] || die "partial file"
refuse "$A" unpack -m 100 -o lim.out log.9.aer; grep -q OUTPUT_LIMIT err || die "output limit"; [ ! -e lim.out ] || die "partial"
refuse "$A" unpack -M 5000 log.9.aer;     grep -q MEMORY_LIMIT err || die "memory limit"
cat log.9.aer bin > tail; refuse "$A" test tail; grep -q trailing err || die "trailing data"
refuse "$A" test log;                     grep -q UNSUPPORTED err || die "magic"
refuse "$A" unpack missing
refuse "$A" pack -L 99 log
refuse "$A" pack -L x log
refuse "$A" frobnicate
(umask 022; cp log private; chmod 600 private; "$A" pack -o private.aer private; "$A" unpack -o private.out private.aer)
ls -l private.aer private.out | grep -vq '^-rw-------' && die "permissions widened"
mkfifo fifo; "$A" pack -o killed.aer fifo & pid=$!
exec 3> fifo; sleep 1; kill -TERM $pid; wait $pid 2>/dev/null && die "survived SIGTERM"; exec 3>&-
[ ! -e killed.aer ] || die "published after a signal"
(trap '' HUP; exec "$A" pack -o nohup.aer fifo) & pid=$!
exec 3> fifo; sleep 1; kill -HUP $pid; cat log >&3; exec 3>&-; wait $pid || die "ignored SIGHUP still kills"
"$A" unpack nohup.aer | cmp - log || die "nohup"
"$A" pack -b 16384 -r 1 -o often.aer log
"$A" list often.aer | awk '$2 == "raw" { e = 1 } END { exit !e }' && die "frequent resets store raw blocks"
ls -A | grep -q tmp && die "temporary file left behind"
echo "cli: ok"
