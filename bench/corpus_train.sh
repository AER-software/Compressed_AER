#!/bin/bash
# Build the train split: bash bench/corpus_train.sh   -> $SCRATCH/corpus/train, manifests/train.csv
H=$(cd "$(dirname "$0")" && pwd); SCRATCH=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}
SPLIT=train OUT=$SCRATCH/corpus/train; . "$H/corpus_lib.sh"
# network-bound jobs, one background lane per upstream host
( snap click.tar repo-snapshots pallets/click BSD-3-Clause 8.4.0 8.4.1 8.4.2 8.5.0 8.5.1
  snap express.tar repo-snapshots expressjs/express MIT v5.0.1 v5.1.0 v5.2.0 v5.2.1 v5.3.0
  snap lua.tar source-tree lua/lua MIT v5.5.1
  patches jq.patch jqlang/jq MIT jq-1.8.2 250 format-patch ) &
( snap fmt.tar repo-snapshots fmtlib/fmt MIT 12.0.0 12.1.0 12.2.0 12.2.1
  snap fzf.tar repo-snapshots junegunn/fzf MIT v0.74.3 v0.74.4 v0.74.5 v0.75.0 v0.76.0
  snap gin.tar source-tree gin-gonic/gin MIT v1.12.0
  patches requests.log psf/requests Apache-2.0 v2.34.2 1200 log ) &
( ghalogs ci-fd.log sharkdp/fd 51083853094 4
  ghalogs ci-ripgrep.log BurntSushi/ripgrep 51006321184 12 ) &
( gharchive ghe-a.jsonl 2024-01-10-3 0 1500000
  gharchive ghe-b.jsonl 2024-01-10-3 3000 9000000 ) &
( hfrows swesmith-a.jsonl SWE-bench/SWE-smith-trajectories default tool MIT 0 10
  hfrows swesmith-b.jsonl SWE-bench/SWE-smith-trajectories default tool MIT 5000 20 ) &
( loghub linux.log Linux.tar.gz Linux.log 0
  loghub apache.log Apache.tar.gz Apache.log 0
  loghub openstack.log OpenStack.tar.gz openstack_normal1.log 8000000 ) &
wait
manifest > "$H/../manifests/train.csv"
# dev-smoke: whole train files, one per family
SM=$SCRATCH/corpus/dev-smoke; mkdir -p "$SM"; head -1 "$H/../manifests/train.csv" > "$H/../manifests/dev-smoke.csv"
for f in express.tar jq.patch linux.log ghe-a.jsonl swesmith-a.jsonl ci-fd.log; do
  ln -f "$OUT/$f" "$SM/$f" && grep "^\"$f\"" "$H/../manifests/train.csv" >> "$H/../manifests/dev-smoke.csv"
done
