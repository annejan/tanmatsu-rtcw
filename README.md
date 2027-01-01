# Return to Castle Wolfenstein for the Tanmatsu

The single-player game Return to Castle Wolfenstein (Gray Matter Interactive, id Software, Activision, 2001) on the
[Tanmatsu](https://tanmatsu.cloud) badge (ESP32-P4, 32 MB PSRAM, 800x480, no graphics chip). The engine and the game code are id
Software's GPL release as kept by [iortcw](https://github.com/iortcw/iortcw). The badge draws every picture in software, at 400x240
shown twice as large.

**You need your own copy of the game**, from [Steam](https://store.steampowered.com/app/9010/) or
[GOG](https://www.gog.com/en/game/return_to_castle_wolfenstein). No file of the game is in this repository or in the app.

## What works

- The whole single-player game in English: all 32 levels, with speech, music and sound, the briefings, the notebook and the scenes that the game plays in the
  level itself.
- Saving and loading: nine places, a quick save, and one for each level reached. "Continue" goes on where you stopped.
- The badge's own keys, a USB mouse and a USB gamepad. Every menu is made for the keys alone, the gamepad alone and the mouse alone.
- Fog, by distance and in rooms. **Sound and picture** in the menu switches it off, which makes some places a little faster.
- The film at the start, if you copy it: once at the first start, and then from the menu.
- Not there: multiplayer, other languages than English, and the two short films that ran behind the menus.
- Textures have half the size of the original, and the picture is coarser than on a PC.

**How far it was tested.** On the badge, by script: `escape1`, `escape2`, `tram`, `village1`, `crypt1`, `crypt2`, `church`, `boss1`,
`dam` and `swf`, and the first scene; with 0.2.0 also `chateau`, `dark`, `norway`, `castle`, `boss2`, `cutscene11`, `dig`, `end`, `factory`, `village2` and
`xlabs`, the last seven for nine seconds each. The other levels ran on a PC only, with the same engine and the badge's limits for memory. A script went
from "New game" to the credits there: in each level a fight with five soldiers, a saved game made and loaded, and then the event that
ends the level. **Nobody has walked through the levels to their ends**, on the badge or on the PC, so a door that does not open would be news to us.
The gamepad and the mouse of these runs were made up by the script.

Measured on the badge on 30 December 2026, by script, with a test build of the same code as 0.1.0:

| Level | Load | Pictures a second, median | In the slowest tenth | With five soldiers, median | In the slowest tenth | Lowest free memory |
|---|---|---|---|---|---|---|
| `escape1`, the first | 13.3 s | - | - | 15.3 | 9.9 | 1.4 MB |
| `village1` | 13.4 s | 16.9 | 10.7 | 13.4 | 10.0 | 3.3 MB |
| `crypt1` | 11.9 s | 15.6 | 13.8 | 12.6 | 9.2 | 4.3 MB |
| `crypt2` | 9.9 s | 24.8 | 18.4 | 17.8 | 13.3 | 7.2 MB |
| `church` | 10.0 s | 33.3 | 18.6 | 19.5 | 13.4 | 6.2 MB |
| `boss1` | 8.7 s | 31.8 | 18.5 | 23.6 | 11.1 | 7.5 MB |
| `dam` | 13.1 s | 17.3 | 8.7 | - | - | 1.3 MB |
| `swf` | 14.1 s | - | - | 15.5 | 11.4 | 1.0 MB |

With the fog of 0.2.0, by script on the same day, eight seconds each with the fog on and off (median pictures a second): `crypt1` 15.8 and 16.4,
`crypt2` 27.0 and 28.5, `dam` 20.7 and 21.0, `escape1` 24.6 and 28.9, `chateau` 32.5 and 37.7, `castle` 26.3 and 28.9, `norway` 22.1 and 22.6. `dark` is slow: 9.5 with
and without fog. The lowest
free memory in 14 levels was 1.4 MB. The film showed 4,128 of its 4,142 pictures, and its sound came too late once.

Both versions were played by hand on the badge on 30 December 2026. 0.1.0: it "runs (pretty good)". 0.2.0, with the film: "looks sounds and plays
great !!"; the film was skipped, and no game was saved. Which levels were played and with which controls was not written down.

## Files of the game

The badge has no room to unpack the game's textures and sounds, so a PC does it once. The tool needs Python 3 with numpy and Pillow, and nothing
else of this repository; it runs on any PC that has these, and there is nothing to build:

```
python3 -m pip install numpy pillow
git clone https://github.com/annejan/tanmatsu-rtcw
python3 tanmatsu-rtcw/tools/convert.py "/path/to/Return to Castle Wolfenstein" /path/to/the/SD/card
```

- The first folder is the one where the game is installed, the second the SD card in a card reader, or any other folder to copy from later.
- It takes under a minute on two cores of a PC when it writes to a disk (measured), longer to a card, and about 750 MB of memory (measured with `-j 2`; with more processes it takes more). It writes 735 MB. The game's own files are
  only read.
- Tested with the files of Steam on openSUSE, with Python 3.13, numpy 2.5 and Pillow 13. Not tested: GOG's edition, whose files were not at
  hand (names in capitals are no problem), Windows, macOS, the original CDs, editions in other languages.

Then the card has:

```
/sd/rtcw/main/pak0.pk3         levels, models and scripts, 581 MB
/sd/rtcw/main/textures.bin     pictures, 31 MB
/sd/rtcw/main/sounds.bin       effects and voices, 57 MB
/sd/rtcw/main/sounds1.bin      music, 10 MB
/sd/rtcw/main/video/wolfintro.roq   the film at the start, 56 MB; the game runs without it
/sd/rtcw/main/save/            made by the app: your saved games
```

**From 0.1.0 to 0.2.0:** the files on your card stay as they are, and so do your saved games. Only the film is new. To make it alone:

```
python3 tanmatsu-rtcw/tools/convert.py "/path/to/Return to Castle Wolfenstein" /path/to/the/SD/card --parts film
```

These files are made from the game, so they are for you alone: do not pass them on.

## Controls

| | Badge or USB keyboard | USB gamepad | USB mouse |
|---|---|---|---|
| Walk, step aside | W A S D | left stick | |
| Turn, look | arrows | right stick | move |
| Fire, other way to fire | Ctrl or Enter, Alt or Z | right trigger, up on the cross | left, middle |
| Use: doors, things, papers | F | X | right |
| Reload | R | Y | |
| Aim, telescope | B | left trigger | |
| Jump, crouch | Space, C (hold) | A, B | |
| Run, kick | Shift, X | press the left stick, the right stick | |
| Lean to the side | Q, E | | |
| Weapon | 1 to 9, Tab, [ and ] | L1, R1 | wheel |
| Use the thing you carry, choose it | ' , comma and full stop | down, left and right on the cross | |
| Notebook | N | Back | |
| Skip a scene or the film | Space, Enter, Esc | A, B | click |
| Quick save, quick load | F2 (orange triangle), F3 (yellow square) | in the menu | |
| Menu | Esc or the power button | Start | |
| Volume | the volume keys, or **Speaker** in the menu | | |
| In the menus: choose, press, back | arrows, Enter, Esc | cross, A, B | move, left |

All of them can be changed in the menu under **Controls**; "Default controls" brings these back. **Leave Wolfenstein** in the menu goes back to the
launcher. The sound starts at the launcher's volume each time; a change in the game holds until you leave it. Saves of the PC game do not load: the badge's records are smaller.

## Build

You need ESP-IDF 6.0.2.

```
git clone --recurse-submodules https://github.com/annejan/tanmatsu-rtcw
cd tanmatsu-rtcw
tools/getengine.sh               # iortcw's source at one commit, with the changes of patches/
make release DEVICE=tanmatsu     # dist/rtcw.bin
```

`make build DEVICE=tanmatsu` makes the build for tests, with a log in `/sd/rtcw/log.txt` and runs by script (`tools/tour.txt`). `NOTES.md` has the
measurements, how the memory was cut to what fits, and the tools.

## Licence

The engine and the game code are id Software's GPL release of Return to Castle Wolfenstein, from [iortcw](https://github.com/iortcw/iortcw), and the app is
under the GNU General Public License, version 3 or later, with id Software's
[additional terms](LICENSES/LicenseRef-RTCW-SP-Additional-Terms.txt). This is a changed version of the original program.
[`LICENSE.md`](LICENSE.md) has the table of all parts, and `metadata/LICENSE` every text.

The icon is drawn by `tools/mkicon.py` and has no artwork of the game. Return to Castle Wolfenstein is a trademark of its owner. This project has no
connection with id Software, ZeniMax Media or Activision, and it is not made or approved by them.
