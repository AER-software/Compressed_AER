#!/bin/bash
# mask.sh: "LABEL i,j,k [-D...]" lines -> wave.sh lines with CTX as a bit mask
while read -r l c rest; do r=0; for i in ${c//,/ }; do r=$((r|1<<i)); done; printf "%s -DCTX${M:-1}=0x%x %s\n" $l $r "$rest"; done
