#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
"""Moves the bytes of the sections that live in PSRAM into arrays in flash, in the linked app.

    fill_image.py application.elf

The launcher's bootloader cannot load a segment to PSRAM. So each section .ef_X (psram.ld.in) becomes one without
contents, as .bss is, and its bytes go to the array ef_X_image in .flash.rodata. The app copies them back.
After tanmatsu-quake3 components/quake3/hot/fill_image.py.
"""
import struct
import sys

PROGBITS, SYMTAB, NOBITS = 1, 2, 8
path = sys.argv[1]
elf = bytearray(open(path, "rb").read())
if elf[:6] != b"\x7fELF\x01\x01":
    sys.exit("fill_image: not a 32-bit little-endian ELF file")
shoff, = struct.unpack_from("<I", elf, 32)
shentsize, shnum, shstrndx = struct.unpack_from("<3H", elf, 46)
sections = [struct.unpack_from("<10I", elf, shoff + i * shentsize) for i in range(shnum)]


def text(table, at):
    start = sections[table][4] + at
    return elf[start:elf.index(0, start)].decode()


symbols = {}
for s in sections:
    if s[1] == SYMTAB:
        for at in range(s[4], s[4] + s[5], 16):
            name, value, size, _, _, shndx = struct.unpack_from("<IIIBBH", elf, at)
            if size and shndx < shnum:
                symbols[text(s[6], name)] = (value, size, sections[shndx])
for section in (".ef_code", ".ef_data_game", ".ef_data_cgame"):
    found = [i for i, s in enumerate(sections) if text(shstrndx, s[0]) == section]
    if len(found) != 1 or sections[found[0]][1] != PROGBITS:
        sys.exit(f"fill_image: no section {section} with contents")
    image = section[1:] + "_image"
    if image not in symbols or symbols[image][2][1] != PROGBITS:
        sys.exit(f"fill_image: no {image} in flash")
    value, room, home = symbols[image]
    _, _, _, address, offset, size, *_ = sections[found[0]]
    if size > room:
        sys.exit(f"fill_image: {size} bytes of {section} do not fit in {room}")
    to = home[4] + value - home[3]
    elf[to:to + size] = elf[offset:offset + size]
    struct.pack_into("<I", elf, shoff + found[0] * shentsize + 4, NOBITS)
    print(f"{section}: {size} bytes at {address:#x}, {room - size} bytes of {image} unused")
open(path, "wb").write(elf)
