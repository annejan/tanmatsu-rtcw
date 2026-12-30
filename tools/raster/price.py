#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/raster/price.py <x.t> <x.fn>: the simulator's counts for each picture, and the functions with the most instructions."""
import sys
rows = [[int(v) for v in l.split("|")[0].split()] for l in open(sys.argv[1])]
for r in rows:
    n, l1, l2, c1, c2 = r[3:8]
    print(f"picture {r[1]:2}: {r[2]:7} pixels {n / 1e6:6.2f} M instructions, {n / r[2]:4.0f} a pixel, lines {l1:6} L1 {l2:5} L2, code {c1:6} L1")
n = sum(r[3] for r in rows) / len(rows)
print(f"mean {n / 1e6:.2f} M instructions, {sum(r[5] for r in rows) / len(rows):.0f} lines")
fn = sorted(((int(w[0]), w[2]) for w in (l.split() for l in open(sys.argv[2]))), reverse=True)
for c, f in fn[:24]:
    print(f"  {c / len(rows) / 1e6:6.2f} M  {f}")
