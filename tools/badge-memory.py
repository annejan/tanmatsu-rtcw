#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
"""The badge's memory table: fixed PSRAM and internal RAM from the app's file, taken blocks from the count of a PC run.

    badge-memory.py <nm> <application.elf> <log of tools/tour.sh with EF_STAT>
"""
import re
import subprocess
import sys

nm, elf, log = sys.argv[1:4]
BARE, PANEL, PLATFORM, STACK, SPARE = 33.50, 0.77, 0.46, 0.52, 1.0  # MB, from the scout of 2026-12-29
sym = {}
for l in subprocess.run([nm, "-S", elf], capture_output=True, text=True).stdout.splitlines():
    w = l.split()
    if len(w) == 4 and w[2] in "bBdD" and 0x48000000 <= int(w[0], 16) < 0x4A000000:
        sym[int(w[0], 16)] = (int(w[1], 16), w[3])
ends = {}
for l in subprocess.run([nm, elf], capture_output=True, text=True).stdout.splitlines():
    w = l.split()
    if len(w) == 3:
        ends[w[2]] = int(w[0], 16)
fixed = ends["_ext_ram_bss_end"] - ends["_ext_ram_bss_start"]
parts = {"code that runs from PSRAM": 0, "start values of the modules": 0}
for at, (size, name) in sym.items():
    if name == "ef_code_area":
        parts["code that runs from PSRAM"] += size
    elif name.startswith("ef_data_"):
        parts["start values of the modules"] += size
for m, what in (("game", "game module, zeroed"), ("cgame", "client game module, zeroed")):
    parts[what] = ends[f"ef_{m}_bss_end"] - ends[f"ef_{m}_bss_start"]
parts["engine, drawing, badge parts"] = fixed - sum(parts.values())
print("| Fixed PSRAM, from the app's file | MB |\n|---|---|")
for k, v in parts.items():
    print(f"| {k} | {v / 1e6:.2f} |")
print(f"| **sum** | **{fixed / 1e6:.2f}** |\n")
text = open(log, errors="replace").read()
print("| Mission's blocks, counted on the PC with the badge's pools | hunk used of 10.49 | textures | all blocks | with the fixed part | free of the 31.7 |\n|---|---|---|---|---|---|")
for f, hunk, heap, peak, tex in re.findall(r"== frame (\d+) hunk (\d+) .*? heap (\d+) heappeak (\d+) tex (\d+)", text):
    whole = (int(peak) + fixed) / 1e6
    print(f"| picture {f} | {int(hunk) / 1e6:.2f} | {int(tex) / 1e6:.2f} | {int(heap) / 1e6:.2f}, highest {int(peak) / 1e6:.2f} | {whole:.2f} | {BARE - PANEL - PLATFORM - STACK - whole:.2f} |")
