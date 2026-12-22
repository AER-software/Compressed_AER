#!/bin/bash
# Evaluate the SURVEY.md predictions from raw CSVs: bash bench/predict.sh [RAWDIR]
R=${1:-$(cd "$(dirname "$0")" && pwd)/results/raw}
# d SPLITDIR CODEC BASE [FAMILY] [MAXBYTES]  -> percent size change of CODEC against BASE over the selected files
d() { cat "$R/$1/$2.csv" "$R/$1/$3.csv" 2>/dev/null | awk -F, -v s="$1" -v a="$2" -v b="$3" -v f="$4" -v m="${5:-0}" \
  '($5==f||f=="")&&(!m||$7<=m)&&$17==1{t[$1]+=$8;n[$1]++} END{if(n[a]&&n[a]==n[b]) printf "  %-11s %-15s vs %-13s %-15s %8.2f%% (%d files)\n",s,a,b,(f==""?"all":f),100*(t[a]/t[b]-1),n[a]; else printf "  %-11s %s vs %s: incomplete\n",s,a,b}'; }
c() { cat "$R/$1/$2.csv" "$R/$1/$3.csv" 2>/dev/null | awk -F, -v s="$1" -v a="$2" -v b="$3" '{e[$1]+=$10;x[$1]+=$14} END{if(e[b]&&x[b]) printf "  %-11s %s/%s CPU ratio: enc %.3f dec %.3f\n",s,a,b,e[a]/e[b],x[a]/x[b]}'; }
echo P1; for s in train val; do d $s xz-lc4-d128m xz-9e; d $s xz-lc4-d128m xz-lc4-d64m; done; for s in solid-train solid-val; do d $s xz-lc4-d128m xz-lc4-d64m; done
echo P2; for s in small-train small-val; do d $s brotli-11 xz-lc4-d64m "" 65536; d $s brotli-11 xz-lc4-d64m; done; for s in train val; do d $s brotli-11 xz-lc4-d64m logs; done
echo P3; for s in train val; do d $s zstd-22 xz-9e; c $s zstd-22 xz-9e; done
echo P4; for s in train val; do d $s 7z-ppmd-o16-m192 xz-9e logs; d $s 7z-ppmd-o16-m192 xz-9e repo-snapshots; done
echo P5; for s in train val; do d $s bzip3-b48 xz-9e logs; d $s bzip3-b48 xz-9e repo-snapshots; done
echo P6; for s in train val; do d $s kanzi-l8 zpaq-m5; c $s kanzi-l8 zpaq-m5; done
echo P7; for s in train val; do cat "$R/$s"/*.csv | awk -F, -v s=$s '$17==1&&$1!="codec"{k=$5 SUBSEP $1;t[k]+=$8;fam[$5];cod[$1]} END{for(f in fam){b="";for(q in cod){v=t[f,q];if(v&&(b==""||v<t[f,b]))b=q} printf "  %-11s smallest in %-18s %s (%d), zpaq-m5 %d\n",s,f,b,t[f,b],t[f,"zpaq-m5"]}}' | sort; done
echo P8; for s in train val solid-train solid-val; do d $s zstd-22-long30 zstd-22; done
echo P9; for s in train val; do d $s libdeflate-12 xz-9e repo-snapshots; done; d dev-smoke zopfli-i15 libdeflate-12
echo P10; d dev-smoke paq8px-5 zpaq-m5; d dev-smoke lpaq8-7 zpaq-m4; d dev-smoke lpaq8-7 xz-lc4-d128m
