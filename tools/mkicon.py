#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: CC0-1.0
"""Draws the app's icons: a castle on a hill by night, one window lit, in front of a large moon.
Drawn from nothing: no game artwork, no emblem of the game and no sign of the time it plays in.

    tools/mkicon.py            # writes metadata/icon16.png, icon32.png, icon64.png
"""
import os

from PIL import Image, ImageDraw

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "metadata")
BIG = 512  # drawn large, then scaled down
SKY, MOON, WALL, SHADE, HILL, LIGHT = (16, 20, 44), (214, 208, 178), (58, 60, 76), (36, 38, 52), (14, 16, 22), (255, 178, 60)


def tower(d, x, top, width, bottom, fill, teeth):
    d.rectangle([x, top, x + width - 1, bottom], fill=fill)
    w = width // (2 * teeth - 1)
    for i in range(teeth):  # the top wall with its gaps
        d.rectangle([x + 2 * i * w, top - w, x + (2 * i + 1) * w - 1, top], fill=fill)


def draw(size):
    im = Image.new("RGB", (BIG, BIG), SKY)
    d = ImageDraw.Draw(im)
    d.ellipse([176, 32, 496, 352], fill=MOON)
    teeth = 2 if size == 16 else 3
    tower(d, 64, 288, 384, 480, SHADE, 6 if size > 16 else 4)
    tower(d, 192, 128, 160, 480, WALL, teeth)
    tower(d, 48, 224, 96, 480, WALL, 2)
    tower(d, 384, 224, 96, 480, WALL, 2)
    d.polygon([(0, 512), (0, 448), (128, 416), (400, 416), (512, 464), (512, 512)], fill=HILL)
    d.rectangle([256, 192, 287, 255], fill=LIGHT)
    if size > 16:
        d.rectangle([80, 288, 111, 319], fill=LIGHT)
        d.pieslice([224, 336, 319, 431], 180, 360, fill=HILL)
        d.rectangle([224, 384, 319, 432], fill=HILL)
    return im.resize((size, size), Image.BOX)


for size in (16, 32, 64):
    draw(size).save(os.path.join(OUT, "icon%d.png" % size), optimize=True)
