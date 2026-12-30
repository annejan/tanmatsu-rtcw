#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# tools/raster/film.sh <x.roq> [pictures]: what the film's most costly stretch and a usual one cost on the badge, in the simulator (see price.sh)
cd "$(dirname "$0")/../.." || exit 1
o=run/raster; mkdir -p $o; S=components/softgl; sim=${SIM:-../tanmatsu-lba2}
python3 -I - "$1" ${2:-24} $o <<'P' || exit 1
import struct, sys
b, n, o = open(sys.argv[1], 'rb').read(), int(sys.argv[2]), sys.argv[3]
at, starts = 8, []      # the first chunk of each picture
new = True
while at + 8 <= len(b):
    kind, size, _ = struct.unpack_from('<HIH', b, at)
    if new and kind in (0x1002, 0x1011): starts.append(at); new = False
    if kind == 0x1011: new = True
    at += 8 + size
most = max(range(len(starts) - n), key=lambda k: starts[k + n] - starts[k])
for name, k in (('most', most), ('usual', len(starts) // 4)):
    open('%s/film-%s.roq' % (o, name), 'wb').write(b[:8 + 16] + b[starts[k]:starts[k + n]])
    print('%s: pictures %d to %d, %d bytes each' % (name, k, k + n, (starts[k + n] - starts[k]) // n))
P
[ $o/rvsim -nt tools/raster/rvsim.c ] || gcc -O2 -frounding-math -w tools/raster/rvsim.c -o $o/rvsim -lm || exit 1
T=$(ls -d ~/.espressif/tools/tools/riscv32-esp-elf/esp-15*/riscv32-esp-elf/bin | tail -1)/riscv32-esp-elf-
A="-march=rv32imafc_zicsr_zifencei_zaamo_zalrsc_xesploop_xespv2p1 -mabi=ilp32f"
for f in tools/raster/film.c $S/raster.c $S/pack4.c; do
    ${T}gcc $A -g -O2 -ffast-math -fno-math-errno -fno-strict-aliasing -fsingle-precision-constant -w -fsigned-char -include components/engine/port/ef_prefix.h -I$S -Icomponents/engine/shim -Icomponents/engine/port -I$S/shim -I$S/sdl -Iwork/code -Iwork/code/client -Iwork/code/qcommon -Iwork/code/renderer -c $f -o $o/film-$(basename $f .c).o || exit 1
done
${T}gcc -march=rv32imafc_zicsr_zifencei -mabi=ilp32f -O2 -w -c $sim/tools/rvsys.c -o $o/rvsys.o || exit 1
${T}gcc $A -nostartfiles -Wl,-Ttext-segment=0x10000000 -Wl,-e,_start -Wl,--unresolved-symbols=ignore-all -o $o/film.rv $o/film-{film,raster,pack4}.o $o/rvsys.o -lm || exit 1
${T}objdump -d $o/film.rv | grep "esp\." > $o/film.pie
for k in most usual; do
    RVSIM_PIE=$o/film.pie RVSIM_SATURATE=1 RVSIM_HOT=0-999 RVSIM_TURNS=$o/film-$k.t RVSIM_FUNCS=$o/film-$k.fn taskset -c ${CORE:-1} $o/rvsim $o/film.rv $o/film-$k.roq > $o/film-$k.log 2>&1
    python3 -I - $o/film-$k.t $k <<'P'
import sys
rows = [[int(v) for v in l.split('|')[0].split()] for l in open(sys.argv[1])]
for name, r in (('decoding', [r for r in rows if r[1] & 1]), ('drawing', [r for r in rows if not r[1] & 1])):
    print('%-7s %s: %d pictures, %.2f M instructions, at most %.2f; %.1f thousand lines from the PSRAM or to it' % (sys.argv[2], name, len(r), sum(q[3] for q in r) / len(r) / 1e6, max(q[3] for q in r) / 1e6, sum(q[5] for q in r) / len(r) / 1e3))
P
done
