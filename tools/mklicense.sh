#!/bin/sh
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Writes metadata/LICENSE, the licence file that goes into the app store with the app: what is in it under which licence,
# then the full text of each (LICENSES/*.txt), the GPL with id Software's additional terms first. tools/mklicense.sh [-]   (-: to the screen)
set -e
export LC_ALL=C  # the same order of the texts everywhere
cd "$(dirname "$0")/.."
first="LICENSES/GPL-3.0-or-later.txt LICENSES/LicenseRef-RTCW-SP-Additional-Terms.txt"
part() {
    printf '\n================================================================\n%s\n' "$(basename "$1" .txt)"
    printf '================================================================\n\n'
    cat "$1"
}
text() {
    cat <<'T'
Return to Castle Wolfenstein for the Tanmatsu
=============================================

Source: https://github.com/annejan/tanmatsu-rtcw

rtcw.bin, the app: GPL-3.0-or-later as a whole, with id Software's additional
terms (LicenseRef-RTCW-SP-Additional-Terms, the second text below). It is a
changed version of the original program: changed for the badge in December 2026.

   The engine and the game code (id Software LLC, a ZeniMax Media
   company; the authors of ioquake3 and iortcw), with changes          GPL-3.0-or-later, additional terms
   MD4 (Andrew Tridgell)                                              GPL-2.0-or-later
   The port                                                           GPL-2.0-or-later, main/ GPL-3.0-or-later
   The ADPCM coder (Stichting Mathematisch Centrum, Amsterdam)        LicenseRef-CWI
   libjpeg (the Independent JPEG Group)                               IJG
   zlib, puff, SDL 2 (headers)                                        Zlib
   tanmatsu-port-kit                                                  MIT, BSD-2-Clause, Unlicense OR CC0-1.0
   ESP-IDF and its components                                         Apache-2.0
   FreeRTOS, badge-bsp, hid-host, TLSF                                MIT, BSD-3-Clause
   picolibc                                                           BSD-3-Clause and others like it
   The compiler's libraries                                           GPL-3.0-or-later WITH GCC-exception-3.1

   This software is based in part on the work of the Independent JPEG Group.

No file of the game's data is in the app.
T
    for f in $first; do part "$f"; done
    for f in LICENSES/*.txt; do
        case " $first " in *" $f "*) ;; *) part "$f" ;; esac
    done
}
if [ "$1" = - ]; then
    text
else
    text > metadata/LICENSE
    wc -c metadata/LICENSE
fi
