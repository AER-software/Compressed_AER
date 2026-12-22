#!/bin/sh
# ts512.sh BIN TMP FILE V0 : csv file,variant,bytes,initial_part ; round trip checked
for o in "-a0 -r0" "-a0" "-l 512 -r0" "-l 512"; do sh rt.sh $1 $2 "$3" $o -b $(stat -f%z "$4") > $2.txt || { cat $2.txt; continue; }
 awk -v n="$(basename "$3")" -v o="$o" '/^in /{print n","o","$4","$6}' $2.txt; done
