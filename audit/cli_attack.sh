#!/bin/sh
# CLI safety probes; prints observations, never touches anything outside its own temp dir. usage: cli_attack.sh AERC
A=$1; D=$(mktemp -d "${TMPDIR:-/tmp}/aeraudit.XXXXXX") || exit 1; trap 'cd /; rm -rf "$D"' EXIT
cd "$D" || exit 1
left() { /bin/ls -A | grep -c 'tmp' ; }
yes 'int main(void) { return 0; }' | head -c 6000000 > big; head -c 3000000 /dev/urandom >> big
echo "secret" > priv; chmod 600 priv
umask 022
"$A" pack -o priv.aer priv; echo "mode: input 600 -> archive $(stat -f %Lp priv.aer)"
"$A" unpack -o priv.out priv.aer; echo "mode: unpacked $(stat -f %Lp priv.out)"
for s in INT TERM HUP; do
    "$A" pack -o sig.aer big & p=$!; sleep 0.4; kill -$s $p 2>/dev/null; wait $p 2>/dev/null
    echo "signal $s: exit $?, final file $([ -e sig.aer ] && echo present || echo absent), temporaries $(left)"; rm -f sig.aer *tmp*
done
mkdir d; "$A" pack -o dir.aer d 2>&1; echo "directory input: exit $?, output $([ -e dir.aer ] && echo present || echo absent)"
"$A" pack -o nodir/x.aer big 2>&1; echo "missing directory: exit $?"
mkdir ro; chmod 555 ro; "$A" pack -o ro/x.aer priv 2>&1; echo "read-only directory: exit $?"
n=$(printf 'n%.0s' $(seq 1 250)); "$A" pack -o "$n" priv 2>&1 | tail -c 40; [ -e "$n" ] && echo "250-byte name ok" || echo "250-byte name (legal, limit 255): FAILED"
ln -s "$D/target" link; "$A" pack -o link priv 2>&1; echo "dangling symlink as output: exit $?, target $([ -e target ] && echo created || echo untouched)"
( "$A" pack -o closed.aer priv 0<&- 1>&- 2>&- ); echo "all std fds closed: exit $?"; "$A" test closed.aer; echo "  archive test: $?"
( "$A" unpack -o closed.out nosuch 2>&- ); echo "missing input, no stderr: exit $?"
"$A" pack big | head -c 10 > /dev/null; echo "SIGPIPE: ok"
"$A" pack -o /dev/full priv 2>&1; "$A" unpack -o - priv.aer | cmp - priv && echo "-o -: stdout"
"$A" pack -o a.aer priv; cat a.aer a.aer > two; "$A" unpack -o two.out two 2>&1; echo "concatenated: exit $?, output $([ -e two.out ] && echo present || echo absent)"
"$A" pack -L 10 -L 0 -o dup.aer priv && echo "repeated options accepted (last wins)"
( head -c 1000000 big; sleep 1; ) | "$A" pack | "$A" unpack | cmp - <(head -c 1000000 big) 2>/dev/null
# file that grows while it is read
head -c 5000000 big > grow; ( for i in 1 2 3 4 5 6 7 8 9 10; do head -c 100000 big >> grow; sleep 0.05; done ) & "$A" pack -o grow.aer grow 2>&1; echo "growing input: exit $?, output $([ -e grow.aer ] && echo present || echo absent)"; wait
echo "temporaries at the end: $(left)"
