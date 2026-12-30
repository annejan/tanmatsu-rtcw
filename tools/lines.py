#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/lines.py <file of tools/lines.sh> [-t]: lines of data from PSRAM by function: a picture, or with -t a tick of the game."""
import collections
import subprocess
import sys

tick = "-t" in sys.argv
KIND = ("read", "write", "memset", "copy from", "copy to")
by = collections.defaultdict(list)
for l in open(sys.argv[1]):
    w = l.split()
    if w[0] == "frames":
        frames, ticks, t = int(w[1]), int(w[3]), [int(x) for x in w[4:]]
    elif not tick or int(w[2]) >> 3 == 2:
        by[w[0]].append((w[1], int(w[2]) & 7, int(w[4]), int(w[5])))
print(f"{frames} pictures, {ticks} ticks; a picture without the server: L1 {t[0] / frames:.0f}, L2 {t[1] / frames:.0f}")
print(f"a tick: L1 {t[4] / ticks:.0f}, L2 {t[5] / ticks:.0f}; the rest of the server a tick: L1 {t[2] / ticks:.0f}, L2 {t[3] / ticks:.0f}")
per = ticks if tick else frames
fun, place = collections.Counter(), collections.Counter()
for f, sites in by.items():
    out = subprocess.run(["addr2line", "-Cfe", f] + [hex(int(s[0], 16) - 1) for s in sites], capture_output=True, text=True).stdout.split("\n")
    for i, (_, k, a, b) in enumerate(sites):
        name, at = out[2 * i][:60], out[2 * i + 1].rsplit("/", 1)[-1].split(" ")[0]
        fun[name] += b
        place[f"{name} {at} {KIND[k]}"] += b
for c, n in ((fun, 35), (place, 45)):
    print()
    for k, v in c.most_common(n):
        print(f"{v / per:8.0f}  {k}")
