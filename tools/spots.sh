#!/bin/bash
# tools/spots.sh <out> [cvars]: the levels of MAPS seen from the places of their soldiers, who fight (host/spots.c), with the build that has the cuts; then docs' table of views.
cd "$(dirname "$0")/.." || exit 1
export STORE_KB=${STORE_KB:-640} EVERY=${EVERY:-100000} QUIT=1000000 STAT=1000000 BASE=${BASE:-basec} BIN=build32c RT_SPOTS=${RT_SPOTS:-40,8,f} T=${T:-120}; o=$1; shift
bash tools/play.sh $o "$@"
python3 -I tools/views.py $o/*.log
