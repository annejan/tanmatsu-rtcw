#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# tools/raster/test-clear.sh: a depth clear in the middle of a picture (test-clear.c)
cd "$(dirname "$0")/../.." || exit 1
S=components/softgl; o=$(mktemp -d) || exit 1
gcc -m32 -msse2 -mfpmath=sse -O2 -ffast-math -fsingle-precision-constant -w -I$S tools/raster/test-clear.c $S/raster.c $S/pack4.c -o "$o/t" -lm && "$o/t"
r=$?; rm -f "$o/t"; rmdir "$o"; exit $r
