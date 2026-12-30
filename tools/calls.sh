#!/bin/bash
# tools/calls.sh <out> <first frame> <last> [level]: which functions run in how many of these pictures (host/calls.c), for
# tools/hot-functions.py and add-functions.py. BUILD=1 builds first, into build32f.
cd "$(dirname "$0")/.." || exit 1
if [ -n "$BUILD" ]; then
    OUT=build32f DEFS="-DCUT -DEF_CALLS -finstrument-functions" bash tools/build.sh | tail -4
    exit
fi
