#!/bin/sh
# "Encoder" of the decode timings: hands bench the archive made before. usage: stored.sh DIR ORIGINAL OUT
exec cp "$1/$(basename "$2").z" "$3"
