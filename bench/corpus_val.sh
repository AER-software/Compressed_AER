#!/bin/bash
# Build the val split: bash bench/corpus_val.sh   -> $SCRATCH/corpus/val, manifests/val.csv
H=$(cd "$(dirname "$0")" && pwd); SCRATCH=${SCRATCH:-/Users/bene/Compressed_AER/scratch/b}
SPLIT=val OUT=$SCRATCH/corpus/val; . "$H/corpus_lib.sh"
D='https://buildd.debian.org/status'; G='https://gitlab.gnome.org/GNOME/gtk/-/jobs'
( snap caddy.tar repo-snapshots caddyserver/caddy Apache-2.0 v2.11.6 v2.11.7 v2.11.8 v2.11.9
  snap clap.tar repo-snapshots clap-rs/clap 'MIT OR Apache-2.0' v4.6.8 v4.6.9 v4.6.10
  patches tornado.patch tornadoweb/tornado Apache-2.0 v6.5.0 400 format-patch ) &
( snap hono.tar repo-snapshots honojs/hono MIT v5.0.2 v5.0.3 v5.0.4 v5.0.5
  snap zlib.tar source-tree madler/zlib Zlib v1.3.2
  snap leveldb.tar source-tree google/leveldb BSD-3-Clause v1.20
  patches libuv.log libuv/libuv MIT v1.51.0 700 log ) &
( fetch deb-bash.log ci-log debian-buildd/bash 5.3-4+b1 'public Debian build log' 0 "$D/fetch.php?pkg=bash&arch=amd64&ver=5.3-4%2Bb1&stamp=1794077304&raw=1"
  fetch deb-coreutils.log ci-log debian-buildd/coreutils 9.12-0.3 'public Debian build log' 0 "$D/fetch.php?pkg=coreutils&arch=amd64&ver=9.12-0.3&stamp=1793403871&raw=1"
  fetch deb-nginx.log ci-log debian-buildd/nginx 1.30.6-8 'public Debian build log' 0 "$D/fetch.php?pkg=nginx&arch=amd64&ver=1.30.6-8&stamp=1796929038&raw=1"
  fetch gtk-ci.log ci-log GNOME/gtk 'pipeline 1170565' 'public GitLab job traces; no explicit licence; local research use only' 0 $G/75699{20,21,22,23,24}/raw ) &
( fetch wikimedia.jsonl jsonl-events wikimedia/recentchange 'since 2026-12-20T00:00:00Z' 'CC BY-SA 4.0 / CC0 event metadata' 9000000 'https://stream.wikimedia.org/v2/stream/recentchange?since=2026-12-20T00:00:00Z' ) &
( hfrows hermes.jsonl lambda/hermes-agent-reasoning-traces kimi train Apache-2.0 0 60 ) &
( loghub zookeeper.log Zookeeper.tar.gz Zookeeper.log 0
  loghub hpc.log HPC.zip HPC.log 8000000
  loghub hadoop.log Hadoop.zip '*container_1445062781478_0011_01_000001.log' 0 ) &
wait
manifest > "$H/../manifests/val.csv"
