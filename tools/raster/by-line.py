#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/raster/by-line.py <name> <function> [lines]: which source lines a function's instructions belong to (run/raster/<name>.addr)."""
import collections, glob, os, subprocess, sys
n, fn = sys.argv[1:3]
T = sorted(glob.glob(os.path.expanduser("~/.espressif/tools/tools/riscv32-esp-elf/esp-15*/riscv32-esp-elf/bin/riscv32-esp-elf-")+"nm"))[-1][:-2]
elf = f"run/raster/{n}.rv"
lo = hi = 0
for l in subprocess.run([T + "nm", "-S", elf], capture_output=True, text=True).stdout.splitlines():
    w = l.split()
    if len(w) == 4 and w[3] == fn: lo, hi = int(w[0], 16), int(w[0], 16) + int(w[1], 16)
rows = [(int(a, 16), int(c), int(m)) for a, c, m in (l.split() for l in open(f"run/raster/{n}.addr"))]
rows = [r for r in rows if lo <= r[0] < hi]
out = subprocess.run([T + "addr2line", "-e", elf] + [hex(r[0]) for r in rows], capture_output=True, text=True).stdout.splitlines()
c, m = collections.Counter(), collections.Counter()
for r, l in zip(rows, out):
    k = os.path.basename(l.split(" ")[0]); c[k] += r[1]; m[k] += r[2]
total = sum(c.values())
src = {}
for k, v in c.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 40):
    f, _, line = k.partition(":")
    p = "components/softgl/" + f
    if os.path.exists(p) and p not in src: src[p] = open(p).read().split("\n")
    text = src[p][int(line) - 1].strip()[:110] if p in src and line.isdigit() else ""
    print(f"{100 * v / total:5.1f}%  {v / 1e6:6.2f} M  {m[k]:7} lines  {k:20} {text}")
