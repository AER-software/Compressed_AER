#!/bin/sh
# timing.sh BIN FILE TMP: minimum encoder CPU seconds of 5 runs per option set, then peak RSS. Encoder CPU = decoder CPU within noise.
for i in 1 2 3 4 5; do for o in "-m 0" "-m 1" "-m 5" "-m 2" "-m 6" "-m 0 -x 8" "-m 0 -x 2" "-m 0 -x 10" "-m 0 -x 255"; do
 echo "$o;$($1 c "$2" $3.g -A 512 $o 2>&1 | sed 's/.*cpu \([0-9.]*\)s.*/\1/')"; done; done | sort -t';' -k1,1 -k2,2n | awk -F';' '!s[$1]++{print $1","$2}'
for o in "-m 0" "-m 6 -x 255"; do for k in "c $2 $3.g -A 512 $o" "d $3.g $3.o"; do echo "$o ${k%% *} $(/usr/bin/time -l $1 $k 2>&1 | awk '/maximum/{print $1/1048576" MiB"}')"; done; done
