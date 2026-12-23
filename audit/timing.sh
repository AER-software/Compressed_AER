#!/bin/sh
# Median of the decode CPU sums against the limit. usage: timing.sh OUT/time/SET.csv...
for f; do echo "## $(basename "$f" .csv)"; echo "| codec | CPU s of each round | median | limit | share | load | failures | max RSS MiB |"; echo "|---|---|--:|--:|--:|---|--:|--:|"
sed 1d "$f" | awk -F, '{ split($1, a, ":"); k = a[2] SUBSEP a[1]; t[k] += $14; if (!(a[2] in o)) { o[a[2]] = 1; name[++n] = a[2] }
    if (a[1] > R) R = a[1]; if (a[1] == 1) lim[a[2]] += .25 + 10 * $7 / 104857600; if (!$17) bad[a[2]]++; if ($15 > rss[a[2]]) rss[a[2]] = $15
    if (!(a[2] in lo) || $18 < lo[a[2]]) lo[a[2]] = $18; if ($18 > hi[a[2]]) hi[a[2]] = $18 }
END { for (i = 1; i <= n; i++) { c = name[i]; s = ""; for (r = 1; r <= R; r++) { v[r] = t[c, r]; s = s sprintf("%s%.2f", r > 1 ? " " : "", v[r]) }
    for (r = 2; r <= R; r++) for (j = r; j > 1 && v[j] < v[j-1]; j--) { x = v[j]; v[j] = v[j-1]; v[j-1] = x }
    m = R % 2 ? v[(R + 1) / 2] : (v[R / 2] + v[R / 2 + 1]) / 2
    printf "| %s | %s | %.2f | %.2f | %.1f%% | %s-%s | %d | %.0f |\n", c, s, m, lim[c], 100 * m / lim[c], lo[c], hi[c], bad[c], rss[c] / 1048576 } }'; done
