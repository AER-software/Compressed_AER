#!/bin/sh
# Final evaluation. usage: final.sh STAGE CLONE WORK OUT SET MANIFEST DATADIR [SET MANIFEST DATADIR]
#   size  one run of every codec in codecs_final.txt per SET with bench/run.sh, one job at a time -> OUT/SET/CODEC.csv
#   keep  writes every codec's archives to WORK/z/SET/CODEC/ and checks them against the sizes of stage size
#   time  waits for a quiet machine (protocol item 7), then ROUNDS (7) decode timings, sets and codecs alternating
#         -> OUT/time/SET.csv; the first column is ROUND:CODEC and the enc_* columns are only a file copy
# CLONE is a built checkout of the candidate; WORK/refs/bin must hold aerc (link to CLONE/build/aerc) and kanzi.
# A holdout manifest also needs BENCH_UNSEAL_HOLDOUT in the environment.
set -u; A=$(cd "$(dirname "$0")" && pwd); C=${CODECS:-$A/codecs_final.txt}
stage=$1 R=$2 W=$3 O=$4; shift 4
export SCRATCH="$W" BENCH_BIN="$W/refs/bin"; mkdir -p "$W/work" "$O"
names=$(grep -v '^#' "$C" | cut -d'|' -f1); bad=0
case $stage in
size) while [ $# -ge 3 ]; do bash "$R/bench/run.sh" "$2" "$3" "$O/$1" "$C" 1; shift 3; done; exit;;
keep) while [ $# -ge 3 ]; do for c in $names; do
        z=$W/z/$1/$c; mkdir -p "$z"
        cmd=$(grep "^$c|" "$C" | cut -d'|' -f3)
        sed 1d "$2" | cut -d, -f1 | tr -d '"' | while read -r f; do
            case $cmd in *'< >') sh -c "${cmd%< >}" < "$3/$f" > "$z/$f.z";;
            *) rm -f "$z/$f.z"; $(echo "$cmd" | sed "s|{b}|$BENCH_BIN|;s|{i}|$3/$f|;s|{o}|$z/$f.z|");; esac </dev/null
            want=$(awk -F, -v f="$f" '$3 == f { print $8 }' "$O/$1/$c.csv"); got=$(stat -f %z "$z/$f.z")
            [ "$want" = "$got" ] || { echo "SIZE DIFFERS $1 $c $f: $want $got"; exit 1; }
        done || bad=1; done; shift 3; done; [ $bad = 0 ] && echo "keep: all sizes as measured"; exit $bad;;
time) mkdir -p "$O/time"; quiet=0; t0=$(date +%s); state=loaded
    while [ $(($(date +%s) - t0)) -lt "${MAXWAIT:-7200}" ]; do
        if [ "$(sysctl -n vm.loadavg | awk '{ print ($2 < 6) }')" = 1 ]; then quiet=$((quiet + 1)); else quiet=0; fi
        [ $quiet -gt 30 ] && { state=quiet; break; }
        sleep 10
    done
    echo "$(date '+%F %T') start, $state, load $(sysctl -n vm.loadavg)" | tee -a "$O/time/log"
    for r in $(seq "${ROUNDS:-7}"); do
        n=$#; i=0
        while [ $i -lt $n ]; do s=$1 m=$2 d=$3; shift 3; set -- "$@" "$s" "$m" "$d"; i=$((i + 3))
            for c in $names; do
                echo "$r:$c|1|sh $A/stored.sh $W/z/$s/$c {f} {o}|$(grep "^$c|" "$C" | cut -d'|' -f4)" > "$W/one.txt"
                "$W/bin/bench" "$W/one.txt" "$m" "$d" "$W/work" "$W/one.csv" || bad=1
                [ -s "$O/time/$s.csv" ] || head -1 "$W/one.csv" > "$O/time/$s.csv"
                sed 1d "$W/one.csv" >> "$O/time/$s.csv"
            done
        done
    done
    echo "$(date '+%F %T') end, load $(sysctl -n vm.loadavg), failures $bad" | tee -a "$O/time/log"; exit $bad;;
esac
