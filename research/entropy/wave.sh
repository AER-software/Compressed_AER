#!/bin/bash
# wave.sh: reads "LABEL [-DNAME=v ...]" lines on stdin, scores them 3 at a time.
sed "s| *$||" | xargs -P3 -L1 research/entropy/score.sh | sort -k2n | cut -c1-${W:-200}
