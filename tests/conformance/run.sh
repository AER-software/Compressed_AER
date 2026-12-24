#!/bin/sh
# Usage: run.sh AERC REF     conformance vectors and round trips. Use - to leave one of them out.
# Exit code 0 only if every check passed.
set -u
LC_ALL=C; export LC_ALL
[ $# -eq 2 ] || { echo "usage: run.sh AERC REF (- skips one)" >&2; exit 2; }
aerc=$1 ref=$2
here=$(cd "$(dirname "$0")" && pwd) || exit 2
for x in "$aerc" "$ref"; do
    [ "$x" = - ] || [ -x "$x" ] || { echo "not executable: $x" >&2; exit 2; }
done
tmp=$(mktemp -d "${TMPDIR:-/tmp}/aerconf.XXXXXX") || exit 2
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
v=$tmp/v
mkdir "$v" "$tmp/gen" || exit 2

fails=0 checks=0
fail() { fails=$((fails + 1)); echo "FAIL: $*" >&2; }

${CC:-cc} -std=c17 -O2 "$here/mkvec.c" -o "$tmp/mkvec" || exit 2

"$tmp/mkvec" -x "$here/vectors" "$v" || exit 2
"$tmp/mkvec" -b "$here/vectors-big.txt" "$v" || exit 2
echo "$(ls "$v"/*.aer | wc -l | tr -d ' ') vectors, including truncated prefixes and large ones"

# check_ref NAME, check_aerc NAME: compare content, or the error name and a nonzero exit code
check_ref() {
    checks=$((checks + 1))
    "$ref" "$v/$1.aer" > "$tmp/out" 2> "$tmp/msg"
    rc=$?
    if [ -f "$v/$1.out" ]; then
        [ $rc -eq 0 ] || { fail "ref $1: exit $rc, $(cat "$tmp/msg")"; return; }
        cmp -s "$tmp/out" "$v/$1.out" || fail "ref $1: wrong content"
    else
        [ $rc -ne 0 ] && [ "$(cat "$tmp/msg")" = "$(cat "$v/$1.err")" ] ||
            fail "ref $1: expected $(cat "$v/$1.err"), got exit $rc, $(cat "$tmp/msg")"
        [ ! -s "$tmp/out" ] || fail "ref $1: output in spite of an error"
    fi
}
check_aerc() {
    for cmd in unpack test; do
        checks=$((checks + 1))
        rm -f "$tmp/aout"
        cp "$v/$1.aer" "$tmp/in.aer"             # keeps error words of the name out of messages
        if [ $cmd = unpack ]; then "$aerc" unpack -o "$tmp/aout" "$tmp/in.aer" > /dev/null 2> "$tmp/msg"
        else "$aerc" test "$tmp/in.aer" > /dev/null 2> "$tmp/msg"
        fi
        rc=$?
        if [ "$1" = wlog-30 ] && [ $rc -ne 0 ] && grep -qw MEMORY_LIMIT "$tmp/msg"; then
            echo "note: aerc $cmd refuses a 2^30 window with MEMORY_LIMIT"
        elif [ -f "$v/$1.out" ]; then
            [ $rc -eq 0 ] || { fail "aerc $cmd $1: exit $rc, $(cat "$tmp/msg")"; continue; }
            [ $cmd = test ] || cmp -s "$tmp/aout" "$v/$1.out" || fail "aerc $cmd $1: wrong content"
        else
            want=$(cat "$v/$1.err")
            [ $rc -ne 0 ] && [ $rc -lt 128 ] && grep -qw -- "$want" "$tmp/msg" ||
                fail "aerc $cmd $1: expected $want, got exit $rc, $(cat "$tmp/msg")"
            [ ! -e "$tmp/aout" ] || fail "aerc $cmd $1: left an output file in spite of an error"
        fi
    done
}

for f in "$v"/*.aer; do
    name=$(basename "$f" .aer)
    [ "$ref" = - ] || check_ref "$name"
    [ "$aerc" = - ] || check_aerc "$name"
done

# --max-output, with and without a stored size: exact fit, then one byte less
if [ "$ref" != - ]; then
    for t in trunc-raw-run:11 unknown-size:205; do
        f=$v/${t%:*}.aer size=${t#*:}
        checks=$((checks + 2))
        "$ref" --max-output "$size" "$f" > /dev/null 2>&1 || fail "ref limit $t: exact limit refused"
        [ "$("$ref" --max-output $((size - 1)) "$f" 2>&1)" = OUTPUT_LIMIT ] || fail "ref limit $t: not enforced"
    done
fi

# round_trips DIR [PACK OPTION..]: a line in DIR/log for each failure
round_trips() {
    d=$1; shift
    mkdir "$d" && : > "$d/log" || return
    for f in "$tmp"/gen/*.raw; do
        what="round trip $(basename "$f" .raw) with options '$*'"
        if ! "$aerc" pack "$@" -o "$d/aer" "$f" 2> "$d/msg"; then echo "$what: pack failed, $(cat "$d/msg")"
        elif ! "$ref" "$d/aer" > "$d/out" 2> "$d/msg"; then echo "$what: ref $(cat "$d/msg")"
        elif ! cmp -s "$d/out" "$f"; then echo "$what: content differs"
        fi >> "$d/log"
        rm -f "$d/aer"
    done
    : > "$d/done"
}
if [ "$aerc" != - ] && [ "$ref" != - ]; then
    "$tmp/mkvec" -g "$tmp/gen" || exit 2
    cat "$here"/../../src/*.c "$here"/../../src/*/*.c > "$tmp/gen/text.raw"
    head -c 900000 "$ref" > "$tmp/gen/program.raw"
    files=$(ls "$tmp"/gen/*.raw | wc -l)
    round_trips "$tmp/r1" &
    round_trips "$tmp/r2" -L 0 &
    round_trips "$tmp/r3" -L 1 &
    round_trips "$tmp/r4" -L 5 &
    wait
    # From r7 on small blocks, so that model state and history cross blocks and RESETs; r9 restarts CM
    # after the smallest distance allowed.
    round_trips "$tmp/r5" -L 9 &
    round_trips "$tmp/r6" -L 11 &
    round_trips "$tmp/r7" -L 5 -w 12 -b 4096 -r 3 &
    round_trips "$tmp/r8" -L 11 -w 12 -b 4096 -r 3 &
    round_trips "$tmp/r9" -L 11 -w 12 -b 4096 -r 16 &
    wait
    round_trips "$tmp/r10" -L 12 &
    round_trips "$tmp/r11" -L 12 -w 15 -T 1 &
    wait
    for d in "$tmp"/r[1-9] "$tmp"/r1[01]; do
        checks=$((checks + files))
        [ -e "$d/done" ] || fail "round trips in $d did not finish"
        while read -r line; do fail "$line"; done < "$d/log"
    done
fi

echo "$checks checks, $fails failures"
[ $checks -gt 0 ] && [ $fails -eq 0 ]
