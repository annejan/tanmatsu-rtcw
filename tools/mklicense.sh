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
   The driver of the BMI270 sensor, in badge-bsp (Bosch Sensortec
   GmbH, Nicolai Electronics)                                         BSD-3-Clause, its notice is below
   picolibc                                                           BSD-3-Clause and others like it
   The compiler's libraries                                           GPL-3.0-or-later WITH GCC-exception-3.1

   This software is based in part on the work of the Independent JPEG Group.

No file of the game's data is in the app.

The notice of the BMI270 driver:

   Copyright (c) 2025 Nicolai Electronics
   Copyright (c) 2023 Bosch Sensortec GmbH. All rights reserved.

   BSD-3-Clause

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are met:

   1. Redistributions of source code must retain the above copyright
       notice, this list of conditions and the following disclaimer.

   2. Redistributions in binary form must reproduce the above copyright
       notice, this list of conditions and the following disclaimer in the
       documentation and/or other materials provided with the distribution.

   3. Neither the name of the copyright holder nor the names of its
       contributors may be used to endorse or promote products derived from
       this software without specific prior written permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
   FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
   COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
   INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
   (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
   SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
   HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT,
   STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
   IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
   POSSIBILITY OF SUCH DAMAGE.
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
