#!/bin/bash
# bash bench/session.sh RUNS MANIFEST DATADIR OUTDIR CODECFILE NAME...: alternating runs, one codec at a time, for comparisons of time.
set -u; H=$(cd "$(dirname "$0")" && pwd); R=$1 M=$2 D=$3 O=$4 C=$5; shift 5
for r in $(seq "$R"); do for n in "$@"; do grep "^$n|" "$C" > "$O.$n.txt" 2>/dev/null || { mkdir -p "$O"; grep "^$n|" "$C" > "$O.$n.txt"; }; bash "$H/run.sh" "$M" "$D" "$O/$r" "$O.$n.txt" 1 | grep -v exit=0; rm "$O.$n.txt"; done; done
# Sum over files of the median over runs.
cat "$O"/*/*.csv | awk -F, '
function med(k, s,  a, m, i, j, t) { m = split(s, a, " "); for (i = 1; i < m; i++) for (j = i + 1; j <= m; j++) if (a[j] + 0 < a[i] + 0) { t = a[i]; a[i] = a[j]; a[j] = t } return a[int((m + 1) / 2)] }
$1 == "codec" { next }
{ k = $1 SUBSEP $3; ew[k] = ew[k] " " $9; ec[k] = ec[k] " " $10; dw[k] = dw[k] " " $13; dc[k] = dc[k] " " $14; z[k] = $8; n[k] = $7; if ($17 != 1) bad[$1]++
  if ($11 > re[$1]) re[$1] = $11; if ($15 > rd[$1]) rd[$1] = $15; if ($18 > hi[$1]) hi[$1] = $18; if (!($1 in lo) || $18 < lo[$1]) lo[$1] = $18 }
END { printf "%-14s %12s %12s %9s %9s %9s %9s %8s %8s %5s %s\n", "codec", "bytes", "compressed", "enc wall", "enc cpu", "dec wall", "dec cpu", "enc MiB", "dec MiB", "bad", "load"
  for (k in z) { split(k, q, SUBSEP); c = q[1]; N[c] += n[k]; Z[c] += z[k]; A[c] += med(k, ew[k]); B[c] += med(k, ec[k]); E[c] += med(k, dw[k]); F[c] += med(k, dc[k]) }
  for (c in Z) printf "%-14s %12d %12d %9.2f %9.2f %9.3f %9.3f %8.0f %8.0f %5d %s-%s\n", c, N[c], Z[c], A[c], B[c], E[c], F[c], re[c] / 1048576, rd[c] / 1048576, bad[c], lo[c], hi[c] }'
