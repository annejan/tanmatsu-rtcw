# Changelog

## 0.2.0

- Fog, as the original has it: by distance over the whole picture, and the fog in rooms and over water with its true curve. **Sound and picture**
  in the menu switches it off.
- The film at the start, with its sound. It is one more file on the card (`tools/convert.py ... --parts film`); the files of 0.1.0 stay as they
  are, and without the film the game runs as before. It plays once at the first start, and from then on from the menu. Every key and button that
  skips a scene skips it.
- A start that hangs, and a game that stands still for a minute, now go back to the launcher, and the next start writes what is known about it, or about a
  crash, to `/sd/rtcw/crash.txt`.
- A card with the game in several pak files, as the test builds had it, loads all levels. The files of `tools/convert.py` were never affected.
- The PC build of the repository links again.

## 0.1.0

- The first version: the single-player game with speech, music, saving and loading; keyboard, USB mouse and USB gamepad. No fog and no films.
