#!/bin/bash
# Tables for bench/INTERACTIONS.md from raw CSVs: bash bench/interactions_table.sh [RAWDIR]
R=${1:-$(cd "$(dirname "$0")" && pwd)/results/raw/ix}; ST="none d512 d48 dig lane d512+dig d48+dig" BK="huff zstd-3 zstd-3-long aerc-9 xz-lc4-d64m bzip3-b48 bsc-b48-e2 aerc-10 aerc-11"
for t in $ST; do awk -F, -v t=$t 'FNR>1{if($17!=1){print "BAD " $0 > "/dev/stderr"; exit 1} print t,$1,$3,$8}' "$R/$t"/*.csv || exit 1; done | awk -v st="$ST" -v bk="$BK" '
 {s[$1,$2]+=$4; f[$1,$2,$3]=$4; F[$3]} END{ns=split(st,S," ");nb=split(bk,B," ");
 h="| backend"; r="|---"; for(i=1;i<=ns;i++){h=h " | " S[i]; r=r "|--:"} h=h " |"; r=r "|"
 print "### Total bytes\n\n" h "\n" r; for(b=1;b<=nb;b++){printf "| %s",B[b]; for(i=1;i<=ns;i++) printf " | %d",s[S[i],B[b]]; print " |"}
 print "\n### Change against the backend alone\n\n" h "\n" r; for(b=1;b<=nb;b++){printf "| %s",B[b]; for(i=1;i<=ns;i++) printf " | %+.1f%%",100*(s[S[i],B[b]]/s["none",B[b]]-1); print " |"}
 print "\n### Interaction I (stage x backend, huff as neutral reference)\n\n" h "\n" r; for(b=2;b<=nb;b++){printf "| %s",B[b]; for(i=1;i<=ns;i++) printf " | %.2f",(s[S[i],B[b]]/s["none",B[b]])/(s[S[i],"huff"]/s["none","huff"]); print " |"}
 print "\n### Dedupe x digit columns within one backend: I = S(both)S(none)/(S(dedupe)S(dig))\n\n| backend | d512, dig | d48, dig |\n|---|--:|--:|"; for(b=1;b<=nb;b++) printf "| %s | %.3f | %.3f |\n",B[b],s["d512+dig",B[b]]*s["none",B[b]]/(s["d512",B[b]]*s["dig",B[b]]),s["d48+dig",B[b]]*s["none",B[b]]/(s["d48",B[b]]*s["dig",B[b]])
 print "\n### Per file, change against the backend alone\n\n| file | backend | d512 | d48 | dig | lane |\n|---|---|--:|--:|--:|--:|"; for(x in F) for(b=2;b<=nb;b++) {printf "| %s | %s",x,B[b]; for(i=2;i<=5;i++) printf " | %+.1f%%",100*(f[S[i],B[b],x]/f["none",B[b],x]-1); print " |"}}'
awk -F, 'FNR>1&&$17==1{split($1,p,"-"); s[p[2],p[3]]+=$8} END{split("NONE LZX BWT",T," ");split("HUFFMAN CM TPAQ",E," ");
 print "\n### Stage x coder inside kanzi, total bytes (I against NONE and HUFFMAN)\n\n| stage | HUFFMAN | CM | TPAQ |\n|---|--:|--:|--:|"; for(i=1;i<=3;i++){printf "| %s",T[i]; for(j=1;j<=3;j++) printf " | %d (%.2f)",s[T[i],E[j]],s[T[i],E[j]]*s["NONE","HUFFMAN"]/(s[T[i],"HUFFMAN"]*s["NONE",E[j]]); print " |"}}' "$R"/grid/*.csv
