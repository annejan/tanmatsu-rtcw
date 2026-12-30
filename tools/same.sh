#!/bin/bash
# tools/same.sh <reference folder> [levels]: the same walk (host/walk.txt) with the build in BIN, a picture every 100 frames, compared with the pictures in
# the reference folder; REF=1 makes them. A run is the same each time, so a difference comes from the build.
cd "$(dirname "$0")/.." || exit 1
ref=$1; shift; out=$ref; [ -n "$REF" ] || out=${OUT_DIR:-/tmp/rtcw-same}; rm -rf $out; mkdir -p $out
export STORE_KB=${STORE_KB:-640} EVERY=100 QUIT=${QUIT:-905} STAT=900 T=${T:-300} EF_CMD="$(cat host/walk.txt)" BASE=${BASE:-basec} BIN=${BIN:-build32c}
one() { CORE=$2 MAPS=$1 bash tools/play.sh $out +set r_detailtextures 0 $MORE; }
export -f one; export out MORE
n=0; for m in ${*:-escape1 swf village2 dam}; do one $m $((${C0:-2} + n % ${CPUS:-2})) & n=$((n + 1)); [ $((n % ${CPUS:-2})) = 0 ] && wait; done; wait
[ -n "$REF" ] || python3 -I tools/same.py $ref $out
grep -H 'need\] frame\|SIGNAL\|written past' $out/*.log | sed 's/.*\///'
