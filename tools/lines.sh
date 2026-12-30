#!/bin/bash
# tools/lines.sh <out> [cvars]: a fight in each of MAPS (host/spots.c) with the badge's caches (host/lines.c): lines from PSRAM a picture and a tick of the
# game, by function, and a line for each tick (host/ticks.c). LINES=<first picture>,<last>. BUILD=1 builds first, into build32l.
cd "$(dirname "$0")/.." || exit 1
[ -z "$BUILD" ] || LDX="-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc" OUT=build32l DEFS="-DCUT -DEF_LINES -mstringop-strategy=libcall -fsanitize=kernel-address --param asan-instrumentation-with-call-threshold=0 --param asan-stack=0 --param asan-globals=0 --param asan-kernel-mem-intrinsic-prefix=0" bash tools/build.sh | tail -4; [ "$BUILD" != 2 ] || exit 0
o=$1; shift; mkdir -p $o
export STORE_KB=640 EVERY=${EVERY:-100000} QUIT=${QUIT:-1000000} STAT=1000000 BASE=${BASE:-basel} BIN=${BIN:-build32l} RT_SPOTS=${RT_SPOTS:-6,100,f} T=${T:-300}
m=$MAPS; LINES_OF=${LINES:-200,600},$o/$m.lines RT_TICKS=$o/$m.ticks bash tools/play.sh $o +set r_detailtextures 0 +set fixedtime 80 "$@"
[ ! -f $o/$m.lines ] || python3 -I tools/lines.py $o/$m.lines -t > $o/$m.txt
