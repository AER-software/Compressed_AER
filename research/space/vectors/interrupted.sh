#!/bin/bash
# interrupted.sh LANES_BIN : input that arrives in pieces decodes the same; input that stops early is refused.
set -eu; L=$1; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; F=PROOFS.md
for m in 1 2 3 4 5 6; do "$L" enc $m < $F > "$T/z"; n=$(wc -c < "$T/z")
  { head -c 1 "$T/z"; sleep 0.05; tail -c +2 "$T/z" | head -c 5000; sleep 0.05; tail -c +5002 "$T/z"; } | "$L" dec | cmp - $F
  for c in 1 $((n/2)) $((n-1)); do if head -c $c "$T/z" | "$L" dec > "$T/o" 2>/dev/null; then echo "mode $m accepted $c of $n bytes"; exit 1; fi; done; done
echo "interrupted reads: ok"
