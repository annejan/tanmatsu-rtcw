#!/bin/bash
# tools/run.sh <map> [args]: the PC build on a map, without a window. T=seconds, HUNK=MB, PICMIP. EF_QUIT, EF_STAT, EF_CMD, CG, SGL_*: host/.
cd "$(dirname "$0")/.." || exit 1
m=$1; shift
exec taskset -c ${CORE:-3} nice -n 15 ionice -c3 timeout ${T:-120} ${BIN:-build32}/rtcwsp +set fs_basepath $PWD/run/${BASE:-base} +set fs_homepath ${RTHOME:-$PWD/run/home} +set com_hunkMegs ${HUNK:-256} \
 +set sv_pure 0 +set vm_game 0 +set vm_cgame 0 +set vm_ui 0 +set com_introplayed 1 +set r_picmip ${PICMIP:-0} +set com_maxfps ${FPS:-60} +set r_mode -1 +set r_customwidth 400 +set r_customheight 240 "$@" ${m:++$( [ -n "$DEV" ] && echo spdevmap || echo spmap ) $m}
