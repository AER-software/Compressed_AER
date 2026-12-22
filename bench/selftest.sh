#!/bin/bash
# Harness self-check: bash bench/selftest.sh   (exit 0 = pass). Known-bad codecs must be caught.
set -u; H=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); mkdir "$T/d" "$T/w"
cc -std=c17 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Wpedantic "$H/bench.c" -o "$T/bench" && cc -std=c17 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Wpedantic "$H/agg.c" -o "$T/agg" || exit 1
printf 'hello hello hello\n%.0s' {1..500} > "$T/d/a"; : > "$T/d/empty"; head -c 5000 /dev/urandom > "$T/d/r"
echo 'file,family,split,bytes,sha256,project' > "$T/m.csv"; for f in a empty r; do echo "\"$f\",\"fam\",\"t\",$(stat -f %z "$T/d/$f"),\"-\",\"p$f\"" >> "$T/m.csv"; done
cat > "$T/c.txt" <<'C'
good|1|gzip -nc < >|gzip -dc < >
store|1|cat < >|cat < >
corrupts|1|gzip -nc < >|cat < >
encfails|1|false|cat < >
missing|1|/nonexistent/x {i} {o}|cat < >
hangs|1|sleep 30|cat < >
C
BENCH_TIMEOUT=1 "$T/bench" "$T/c.txt" "$T/m.csv" "$T/d" "$T/w" "$T/o.csv" 2>/dev/null; rc=$?
f=0; t() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; f=1; fi; }
n() { awk -F, -v c="$1" -v o="$2" '$1==c&&$17==o' "$T/o.csv" | wc -l | tr -d ' '; }
t "failures give exit 1" '[ $rc = 1 ]'
t "good codec passes 3/3" '[ $(n good 1) = 3 ]'
t "identity size is exact" '[ $(awk -F, "\$1==\"store\"&&\$7==\$8" "$T/o.csv" | wc -l) = 3 ]'
t "wrong decode is caught" '[ $(n corrupts 0) = 3 ]'
t "encoder failure is caught" '[ $(n encfails 0) = 3 ]'
t "missing program is caught" '[ $(n missing 0) = 3 ]'
t "timeout kills and fails" '[ $(n hangs 0) = 3 ]'
sed 's/"t"/"holdout"/' "$T/m.csv" > "$T/h.csv"; "$T/bench" "$T/c.txt" "$T/h.csv" "$T/d" "$T/w" "$T/h.out" good 2>/dev/null; rc=$?
t "holdout is refused" '[ $rc = 2 ] && [ $(wc -l < "$T/h.out") = 1 ]'
sed 's/5000/5001/' "$T/m.csv" > "$T/s.csv"; "$T/bench" "$T/c.txt" "$T/s.csv" "$T/d" "$T/w" "$T/s.out" good 2>/dev/null; rc=$?
t "size mismatch with manifest is refused" '[ $rc = 2 ]'
"$T/agg" -b store -c good "$T/o.csv" > "$T/r.md"; rc=$?
want=$(awk -F, '$1=="good"{g+=$8}$1=="store"{s+=$8}END{printf "%+.3f%%",100*(g/s-1)}' "$T/o.csv")
t "agg total matches awk ($want)" '[ $rc = 0 ] && grep -qF "| t | good | store | $want |" "$T/r.md"'
t "agg disqualifies failing codecs" 'grep "^| corrupts " "$T/r.md" | grep -q "NO: 3 failed"'
exit $f
