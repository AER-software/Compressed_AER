#!/bin/sh
# san.sh: the sanitizer test suite with its test binaries run side by side (make sanitize runs them one by one). Not covered: test-reference.
F=${F:-/Users/bene/Compressed_AER/scratch/h}; B=$F/san; S="-fsanitize=address,undefined"
make -s -j4 B="$B" OPT="$S -fno-sanitize-recover=all -g -O1" LDFLAGS="$S" release "$B/t/frame" "$B/t/lz/lz" "$B/t/entropy/cm" "$B/t/entropy/spec" || exit 1
for t in frame lz/lz entropy/cm entropy/spec; do ( "$B/t/$t" > "$B/$(basename $t).log" 2>&1; echo "$t rc=$?" >> "$B/rc.$$" ) & done
( sh tests/cli.sh "$B/aerc" > "$B/cli.log" 2>&1; echo "cli rc=$?" >> "$B/rc.$$" ) &
wait; cat "$B/rc.$$"; ! grep -qv 'rc=0' "$B/rc.$$"
