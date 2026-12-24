#!/bin/bash
# oracle.sh DIR [EXTRA_AERC_DIR]: per-file oracle over rivals (the reference ensemble of section 1.3), one tag byte per file, against aerc.
# Two pools: every rival, and rivals that individually meet the archive limits on the whole set (decode CPU and RAM, encode CPU and RAM).
# Regret and choice counts included. Labelled as an ensemble: no single tool produces it.
set -eu; awk -F, 'FNR==1{next} { f=$3; c=$1; if(!((c,f) in z)&&!(f in seen)){seen[f]=1;files++} z[c,f]=$8; n[f]=$7; codec[c]=1; dc[c]+=$14; ec[c]+=$10; if($15>dr[c])dr[c]=$15; if($11>er[c])er[c]=$11 }
END { for(f in seen){N+=n[f]; lim+=.25+10*n[f]/104857600; el+=.25+120*n[f]/104857600}
  for(p=0;p<2;p++){ s=0; delete pick; for(f in seen){ b=""; for(c in codec){ if(c~/^aerc/||!((c,f) in z))continue; if(p&&(dc[c]>lim||dr[c]>268435456||ec[c]>el||er[c]>1073741824))continue; if(b==""||z[c,f]+0<b+0){b=z[c,f];w=c} } s+=b+1; pick[w]++ }
    t[p]=s; printf "%s: %d bytes on %d files, choices:", p?"oracle over rivals within the limits":"oracle over all rivals", s, files; for(w in pick)printf " %s %d",w,pick[w]; print "" }
  for(c in codec) if(c~/^aerc-(9|10|11)$/){s=0;for(f in seen)s+=z[c,f]; printf "%s: %d bytes, %+.1f%% against all, %+.1f%% against those within the limits\n",c,s,100*(s/t[0]-1),100*(s/t[1]-1)} }' "$1"/*.csv ${2:+"$2"/aerc-*.csv}
