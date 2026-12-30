#!/bin/bash
# tools/play.sh <out> [cvars]: the levels of MAPS by script (host/walk.txt or RT_SPOTS), one after the other, a log for each. Settings as in tanmatsu-eliteforce's tools/play.sh.
cd "$(dirname "$0")/.." || exit 1
o=$1; shift; mkdir -p $o
export SGL_THREADS=1 SGL_STATS=1 DEV=1 T=${T:-150}
for m in ${MAPS:-escape1 swf village2 rocket forest}; do
 h=$(mktemp -d ${RT_TMP:-/tmp}/rtcw.XXXX)
 SGL_EVERY=${EVERY:-300} SGL_DUMP=$o/${m}_ EF_STAT=${STAT:-300} EF_CMD="$EF_CMD" CG=${SPAN:+$SPAN,$o/$m.cg} EF_QUIT=${QUIT:-310} RTHOME=$h bash tools/run.sh $m +set fixedtime 50 +set com_maxfps 0 +set r_lodbias 1 +set r_picmip ${MIP:-1} +set r_picmip2 ${MIP2:-2} +set com_recommendedSet 1 "$@" > $o/$m.log 2>&1
 grep -q '\[quit\]\|\[count\]' $o/$m.log || echo "BAD $m: $(tail -1 $o/$m.log)"
done
