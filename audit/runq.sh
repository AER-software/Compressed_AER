#!/bin/sh
# One heavy job at a time. usage: runq.sh DIR    Runs DIR/jobs/NAME.sh in name order, log in DIR/logs/NAME.log, until
# DIR/jobs/stop exists and nothing is left. New jobs may be added while it runs.
cd "$1" || exit 1
mkdir -p jobs logs finished
while :; do
    j=$(/bin/ls jobs | grep '\.sh$' | head -1)
    if [ -z "$j" ]; then [ -e jobs/stop ] && exit 0; sleep 2; continue; fi
    n=${j%.sh}; t=$(date +%s)
    nice -n 20 taskpolicy -b sh "jobs/$j" > "logs/$n.log" 2>&1
    echo "$n exit=$? $(($(date +%s) - t))s" >> logs/summary
    mv "jobs/$j" finished/
done
