#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
"""Adds to components/engine/psram/functions.txt what runs in many pictures but is never busy (tools/calls.sh).

    add-functions.py <KB to add at most> <least part of the pictures> <application.elf> <file of tools/calls.sh>

A sample of the PC's time misses these. On the badge the caches are empty again by the next picture, so each of them comes
from flash again, at five times the price of a line from PSRAM.
"""
import collections
import re
import subprocess
import sys

room, least, elf, calls = int(sys.argv[1]) * 1024, float(sys.argv[2]), sys.argv[3], sys.argv[4]
LIBS = {"qagame": "game", "cgame": "cgame", "rtcwsp": "engine"}     # by the file of the PC build
TXT = "components/engine/psram/functions.txt"


def bare(n):
    return re.sub(r"\.(isra|constprop|part|cold).*", "", n)


size, flash = collections.Counter(), set()
for l in subprocess.run(["nm", "-S", elf], capture_output=True, text=True).stdout.splitlines():
    w = l.split()
    if len(w) == 4 and w[2] in "tTwW":
        size[bare(w[3])] += int(w[1], 16)
        if 0x40000000 <= int(w[0], 16) < 0x48000000:
            flash.add(bare(w[3]))
by = collections.defaultdict(list)
for l in open(calls):
    f, at, pictures, count, of = l.split()
    by[f].append((at, int(pictures) / int(of)))
found = {}
for f, v in by.items():
    out = subprocess.run(["addr2line", "-f", "-e", f] + ["0x" + a for a, _ in v], capture_output=True, text=True).stdout.split("\n")
    for i, (_, part) in enumerate(v):
        lib = next((v for k, v in LIBS.items() if k in f), None)
        if lib and "/softgl/" not in out[2 * i + 1] and part >= least and out[2 * i] in flash:
            found[(lib, out[2 * i])] = max(part, found.get((lib, out[2 * i]), 0))
have, used, new = set(open(TXT).read().split("\n")), 0, []
for (lib, fn), part in sorted(found.items(), key=lambda x: -x[1]):
    if f"{lib} {fn}" not in have and used + size[fn] <= room:
        used += size[fn]
        new.append(f"{lib} {fn}")
with open(TXT, "a") as f:
    f.write("# Seldom busy, but in many pictures (tools/add-functions.py).\n" + "\n".join(new) + "\n")
print(f"{len(new)} functions, {used} bytes")
