#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# tools/raster/price.sh <name> <x.frame>...: draws the pictures of host/dump.c on the PC (pixels to run/raster/<name>/) and with the
# badge's compiler in the simulator of a tanmatsu-lba2 checkout beside this one (counts to run/raster/<name>.t and .fn).
cd "$(dirname "$0")/../.." || exit 1
n=$1; shift; o=run/raster; mkdir -p $o/$n
S=components/softgl; sim=${SIM:-../tanmatsu-lba2}
[ $o/rvsim -nt tools/raster/rvsim.c ] || gcc -O2 -frounding-math -w tools/raster/rvsim.c -o $o/rvsim -lm || exit 1
T=$(ls -d ~/.espressif/tools/tools/riscv32-esp-elf/esp-15*/riscv32-esp-elf/bin | tail -1)/riscv32-esp-elf-
I="-I$S"
gcc -m32 -msse2 -mfpmath=sse -O2 -ffast-math -fsingle-precision-constant -w $I tools/raster/replay.c $S/raster.c $S/pack4.c -o $o/$n.pc -lm || exit 1
A="-march=rv32imafc_zicsr_zifencei_zaamo_zalrsc_xesploop_xespv2p1 -mabi=ilp32f"
for f in tools/raster/replay.c $S/raster.c $S/pack4.c $S/vec_test.c; do
    ${T}gcc $A -g -O2 -ffast-math -fno-math-errno -fno-strict-aliasing -fsingle-precision-constant -w $I -c $f -o $o/$(basename $f .c).o || exit 1
done
${T}gcc -march=rv32imafc_zicsr_zifencei -mabi=ilp32f -O2 -w -c $sim/tools/rvsys.c -o $o/rvsys.o || exit 1
${T}gcc $A -nostartfiles -Wl,-Ttext-segment=0x10000000 -Wl,-e,_start -Wl,--unresolved-symbols=ignore-all -o $o/$n.rv $o/{replay,raster,pack4,vec_test,rvsys}.o -lm || exit 1
${T}objdump -d $o/$n.rv | grep "esp\." > $o/$n.pie
taskset -c 1 $o/$n.pc "$@" -o $o/$n > $o/$n.pc.txt || exit 1
RVSIM_ADDR=$o/$n.addr RVSIM_PIE=$o/$n.pie RVSIM_SATURATE=1 RVSIM_HOT=0-999 RVSIM_TURNS=$o/$n.t RVSIM_FUNCS=$o/$n.fn taskset -c 1 $o/rvsim $o/$n.rv "$@" > $o/$n.log 2>&1
tail -2 $o/$n.log
python3 -I tools/raster/price.py $o/$n.t $o/$n.fn
