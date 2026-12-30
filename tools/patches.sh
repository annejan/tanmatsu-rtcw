#!/bin/bash
# tools/patches.sh: what was changed in iortcw's single-player code, written to patches/engine.patch. To make the sources:
#   git clone https://github.com/iortcw/iortcw upstream; git -C upstream checkout 438e7d4
#   mkdir work; cp -r upstream/SP/code work/code; patch -d work/code -p1 < patches/engine.patch
cd "$(dirname "$0")/.." || exit 1
(cd upstream/SP/code && LC_ALL=C diff -ur --unidirectional-new-file . ../../../work/code) | grep -v '^Only in ' |
    sed -E 's|^diff -ur .*||; /^$/d; s|^--- \./([^\t]*).*|--- code/\1|; s|^\+\+\+ \.\./\.\./\.\./work/code/([^\t]*).*|+++ code/\1|' > patches/engine.patch
wc -l patches/engine.patch
