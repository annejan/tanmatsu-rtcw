#!/bin/sh
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Fetches the source that is not in this repository, at one commit, and puts this port's changes on it:
#   upstream/SP       iortcw's single-player code as its authors have it, without the libraries that the port does not use
#   work/code         the same with patches/engine.patch: this is built, with main/ui/menudef.h beside it
# It does nothing when work/ is there. tools/patches.sh writes the patch again after a change in work/code.
#
# tools/getengine.sh
set -e
cd "$(dirname "$0")/.."
[ ! -d work ] || { echo "work/ is there"; exit 0; }
[ ! -e upstream.part ] || { echo "upstream.part is left from a run that stopped: remove it first" >&2; exit 1; }
if [ ! -d upstream ]; then
    commit=438e7d413b5f7277187c35b032eb0ef9093ae778
    git init -q upstream.part
    git -C upstream.part remote add origin https://github.com/iortcw/iortcw
    git -C upstream.part sparse-checkout set --no-cone "/SP/code/" "/SP/COPYING.txt" "/SP/main/ui/menudef.h" "!/SP/code/SDL2/" "/SP/code/SDL2/include/" "!/SP/code/libs/" \
        "!/SP/code/rend2/" "!/SP/code/AL/" "!/SP/code/curl-7.60.0/" "!/SP/code/freetype-2.9/" "!/SP/code/libogg-1.3.3/" "!/SP/code/libvorbis-1.3.6/" \
        "!/SP/code/opus-1.2.1/" "!/SP/code/opusfile-0.9/"
    git -C upstream.part fetch -q --depth 1 --filter=blob:none origin "$commit"
    git -C upstream.part -c advice.detachedHead=false checkout -q FETCH_HEAD
    mv upstream.part upstream
fi
rm -rf work.part
mkdir -p work.part/main/ui
cp -r upstream/SP/code work.part/code
cp upstream/SP/main/ui/menudef.h work.part/main/ui/  # code/ui/ui_shared.h asks for it
patch -s -p1 -d work.part/code < patches/engine.patch
mv work.part work
echo "work/code is ready: iortcw at $(git -C upstream rev-parse --short HEAD) with patches/engine.patch"
