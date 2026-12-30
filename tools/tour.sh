#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# tools/tour.sh <out> [args]: the badge's run by itself (tools/tour.txt) on the PC, with the badge's pak, settings and pools, and without menus.
# BIN and BASE as in tools/run.sh; FPS: pictures a second, 12 as on the badge.
cd "$(dirname "$0")/.." || exit 1
o=${1:?tools/tour.sh <out>}; shift; mkdir -p "$o/home"
export SGL_THREADS=1 STORE_KB=${STORE_KB:-1024} EF_SHOTS=$o EF_TOUR=${TOUR:-tools/tour.txt} RTHOME=$o/home BASE=${BASE:-baset} BIN=${BIN:-build32t} T=${T:-240}
FPS=${FPS:-12} PICMIP=1 bash tools/run.sh "" +set r_lodbias 1 +set r_picmip2 2 +set r_gamma 1.6 +set com_recommendedSet 1 +set r_detailtextures 0 +set sv_cheats 1 "$@" > "$o/log.txt" 2>&1
grep 'AUTORUN\|SIGNAL\|ERROR\|Sys_Error' "$o/log.txt"
