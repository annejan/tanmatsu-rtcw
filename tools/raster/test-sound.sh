#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# tools/raster/test-sound.sh: the mixer's vector code and its C (work/code/client/snd_mix.c), built with the badge's compiler and compared in
# the simulator. It prints the instructions for 400,000 samples and the test. The simulator does the instructions as the manual says: the badge has its own test.
cd "$(dirname "$0")/../.." || exit 1
o=run/raster; mkdir -p $o; sim=${SIM:-../tanmatsu-lba2}
gcc -O2 -frounding-math -w tools/raster/rvsim.c -o $o/rvsim -lm || exit 1
T=$(ls -d ~/.espressif/tools/tools/riscv32-esp-elf/esp-15*/riscv32-esp-elf/bin | tail -1)/riscv32-esp-elf-
{ echo '#include <stdio.h>
#define Com_Printf printf'
  sed -n '/^static void S_PaintSamplesC/,/^#ifdef RT_CHECK_SOUND/p' work/code/client/snd_mix.c | sed '$d'
  echo 'int buffer[4096 * 2] __attribute__((aligned(16))); short sound[4096 + 8];
int main(int argc, char** argv) { for (int i = 0; i < 100; i++) S_PaintSamples(buffer + i % 4 * 2, sound + i % 16, 4000, 30000, 20000); return 0; }'; } > $o/sound.c
A="-march=rv32imafc_zicsr_zifencei_zaamo_zalrsc_xesploop_xespv2p1 -mabi=ilp32f"
${T}gcc -march=rv32imafc_zicsr_zifencei -mabi=ilp32f -O2 -w -c $sim/tools/rvsys.c -o $o/rvsys.o || exit 1
${T}gcc $A -O2 -w -c $o/sound.c -o $o/sound.o || exit 1
${T}gcc $A -nostartfiles -Wl,-Ttext-segment=0x10000000 -Wl,-e,_start -Wl,--unresolved-symbols=ignore-all -o $o/sound.rv $o/sound.o $o/rvsys.o -lm || exit 1
${T}objdump -d $o/sound.rv | grep "esp\." > $o/sound.pie
RVSIM_PIE=$o/sound.pie $o/rvsim $o/sound.rv
