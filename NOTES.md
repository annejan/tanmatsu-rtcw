# Notes

Measurements, what was changed and why, and what other ports can use. "PC" is a 32-bit build without a window that has the badge's cuts and pools (`tools/build.sh`);
"badge" is the Tanmatsu. MB is 10^6 bytes, KB is 1024. The builds before 0.1.0 were tests, called milestones 3 to 7 here; their numbers are kept, so what an older section
says may have changed since. Their packages (`run/milestone...`) and scripts (`host/scripts/milestone...`), the scout (`SCOUT.md`) and a few tools for
counting that it used are not in this repository. All results here are from runs by script; 0.1.0 was also played by hand on 2026-12-30, without measurements.

## Decisions

- Start from tanmatsu-eliteforce: its software GL (`components/softgl`, from there at 2334722 with the depth-clear repair of 32da9eb; since then with changes of its own, see "Speed"), port layer, tools and layout.
- The two game modules are linked into the app, each as one object with its names hidden (`components/engine/module.cmake`). There is no plug-in file on the card.
- First milestone: `escape1` alone, run by script (`tools/tour.txt`). Third build: the first mission (`cutscene1`, `escape1`, `escape2`, `tram`) by hand. The test builds had the slug `test.rtcw`.
- Menus are our own (`port/rt_ui.c`): the game's module needs 2.25 MB of tables. They take only the texts of the briefing, notebook and papers from the game's files. Each row works with the keys, with a pad and with the mouse.
- After the end of a level the game waited 12 s before the next; now 5 s, and 1.5 s after a scene, as the badge loads for longer than a PC did.
- Data on the card is made on the PC: `tools/convert.py <folder of the game> <card>`, one command, 40 s on two cores. `pak0.pk3` without compression, so that poses and maps are read in place; `textures.bin`, all pictures at their size on the badge, packed and with the gamma in them; `sounds.bin` and `sounds1.bin` (music), 4-bit ADPCM at 22050 Hz.
- Textures: half size (`r_picmip 1`), of the characters a quarter (`r_picmip2 2`, as the game chooses itself), 4 bits in memory, unpacked into a store of 1024 KB (it was 640, and too small: textures got blurry and a wire fence and barbed wire were lost). No detail textures. Nearest models one step coarser (`r_lodbias 1`).
- One panel buffer: saves 0.77 MB, a picture may show a seam while it changes. Since port kit v0.2.1 `tpk_display` does this itself, so `port/rt_panel.c` is gone.
- Brightness: `r_gamma 1.6`, worked into the textures and the light when they load (the engine had none, as there is no hardware gamma). It costs nothing in play.
- The portal sky is drawn after the level, and only where the level left holes.
- Ticks stay 50 ms. One long tick when a picture takes longer (Elite Force's `sp_longticks`) would save about 3 ms a picture here (estimated) and changes how fights go.
- Sources: iortcw 438e7d4, folder `SP`. `work/code` is not in the repository; `tools/getengine.sh` makes it with `patches/engine.patch`.
- Licence: iortcw is GPL-3.0-or-later with id's additional terms. The game's files are never committed.

## Memory

Room on the badge (Elite Force's figures): 33.50 for a bare app, less panel 0.77, display, sound, card and log 0.46, stacks 0.52: **31.75 at any moment**, and **30.75 in play** to keep 1.0 free.

Blocks measured on the PC by `host/stats.c` (150 pictures of a walk after the load) with the pools and settings of the badge; the fixed part, 5.34, is from the badge's own `application.elf`. `ELF=build/tanmatsu/application.elf tools/need.py`;

| Level | In play | Highest | |
|---|---|---|---|
| swf | 30.16 | 31.09 | with the routes of the wide enemies, 2.1 MB |
| escape1 | 29.74 | 30.68 | |
| dam | 30.18 | 31.10 | |
| norway | 29.83 | 30.82 | |
| dark | 29.61 | 31.45 | the highest of all |
| village2 | 28.85 | 30.01 | |
| the other 20 | 23.8 to 29.2 | 24.7 to 30.1 | |

**That table is wrong for the levels that do not fill the pool.** It counted the used part of the 13 MB pool only, and the unused part is lost to everything else. With 13 MB `dam` needed 33.5 MB and would not have fitted.
Nor did it see that free memory in pieces is of no use to a large block. Both are repaired (next section), and the count is now made with the badge's own allocator.

### The heap as the badge has it

`host/heap.c` compiles the TLSF allocator of the ESP-IDF that builds the app into the PC build, over one piece of memory. `RT_HEAP=<bytes>` turns it on, and then all blocks of our own code come from it, in the order and size of the badge (both are 32 bits).
A level that does not fit there stops the PC run. The size is 25,300,000 bytes: the badge has 26,426,816 free before the engine starts, and about 1.1 MB goes to what the PC build does not have (pictures, tasks, sound).
It was chosen so that the PC run of build 3b shows the badge's figures: 3,404,736 bytes free in `cutscene1` against 3,401,124 on the badge, and 1,324,468 in `escape1` against 1,228,568 (measured, both with a size of 25,400,000).

With it, build 3b (50eed7e) stopped on the PC where it stopped on the badge, 78 s into the run: `escape2` after `escape1`, in `AAS_LoadAASFile()`. Free were 7.44 MB, but the largest block had 1.54 MB.
Some thousand small blocks that stay for good (cvars, names of sounds, texts between server and client) had come to lie between the large blocks of `escape1`. The file of the soldiers' ways then wanted 7 MB for a moment: 3.9 MB for the file, and 3.1 MB for a copy without the faces that are not of ladders.

Three repairs:

- `ef_small.c`: small blocks of `Z_Malloc()` (up to 1,100 bytes) have a heap of their own, 192 KB, taken before the first level. 140 KB is the most that a whole run used.
- `AAS_LoadLadders()` in `be_aas_optimize.c` keeps the faces of ladders while it reads, through a window of 16 KB. For all 39 files of the 32 maps the result is the same as before (counts and sums compared). It takes no large block of the heap besides the hunk.
- `RT_HUNK_MB` is 8.5, less than most levels need. The pool lies empty while a level begins, and the 4.5 MB more are then free.

After `escape1` the largest free block is now 10.5 MB on the PC, where it was 1.5. `host/scripts/mission-twice.txt` plays all levels of the first mission twice in one run, with a saved game loaded in between; the free memory does not shrink from round to round.
Also repaired: 15 KB (`AAS_Shutdown()`), 96 KB at each way back to the menu (`SV_Shutdown()`) and some 1 KB for each level (`CG_LoadTranslationStrings()`) stayed behind.
No block of the bot library is used without a look now: `ef_no_memory()` stops with the size, the address of the caller, the free bytes and the largest block. The hunk's two messages say the same.

Free memory of all levels, in a fight, with the badge's allocator on the PC (estimated for the badge): `docs/free.txt`. The lowest are `dam` 1.15 MB, `swf` 1.19, `escape1` 1.40, `norway` 1.42 and `dark` 1.50; the others have 1.9 or more. Build 3c had 0.75, 0.57, 0.98, 1.00 and 0.92 there.
With five soldiers fighting in `dam` and `swf`, 1.04 to 1.08 MB stays free, and loading a saved game takes it to 0.82 for a moment. The stop rule is 1 MB in play, and the badge may have 0.1 MB less than this model.

### A heap for the engine alone (milestone 5)

Build 4 stopped on the badge while it loaded `swf`, the third level of the run: `Hunk_Alloc: no memory for 448 bytes`, with 4,262,256 bytes free and 49,152 in the largest block. The hunk goes on in pieces of 64 KB, and there was no hole of 64 KB left.
After each level the badge had as much free as the PC's model, but in more pieces (bytes; badge measured, build 4):

| | Free, badge | Largest block, badge | Largest block, PC model |
|---|---|---|---|
| before `escape1` | 12,692,924 | 12,058,624 | 12,058,624 |
| after `escape1` | 12,509,500 | 2,818,048 | 10,747,904 |
| after `dam` | 12,359,704 | 1,540,096 | 10,747,904 |

The badge kept about 21 KB more than the PC after `escape1`. The PC's heap has the engine's blocks only; the badge's heap is also that of the drivers, the C library and the tasks.
With somebody else in the PC's heap who takes 40 bytes at each twelfth request and keeps them (`RT_STRANGER=12,3000,40`), the PC gives the same picture: 1,540,096 after `escape1`, 1,409,024 after `dam`, 49,152 while `swf` loads, and `swf` stops. The alignment of the textures (128 bytes on the badge) is not the cause: the model has it now, and it changed nothing.
**Who** the others are: read in the log of milestone 5 (badge). At the start they have 647,524 bytes in 54 blocks. After `escape1` there are 21,560 bytes more in 21 blocks: buffers of open files (512 and 1024 bytes), blocks of 16 to 216 bytes of the USB host and its devices, and semaphores of 80 bytes.
From `dam` on there were 746 blocks: the paths of the cameras came from the C++ `new` and went past the engine's heap, and nothing took them away at the end of a level. `splines.cpp` now takes them from the engine's heap, and `CL_ShutdownCGame()` clears them.

The repair does not need the name: `ef_heap.c` takes nearly all free PSRAM in one block before the engine starts, and shares it with nobody. The system keeps 960 KB: 608 for the pictures of the display and the sound's ring, 22 seen for others, the rest spare. `malloc()` of the engine, the game and softgl is that heap (`ef_heap.h`, included before each file); what does not fit there may use the system's heap down to its last 200 KB.
A piece of the hunk may also be smaller than 64 KB now when no such hole is left.
Measured on the badge (milestone 5): the engine's heap is 25,436,416 bytes. Its largest block before `dam`, `swf`, `tram` and `village1` was 11.0 MB each time, and 7.9 MB before the second `tram`. The least since the start was 936 KB, while `swf` loaded its saved game; the PC's model said 950 KB.
The model of the PC is this heap from now on: `RT_HEAP=25400000`. In the steps of the load it is within 20 KB of the badge.

The small blocks (`ef_small.c`) grew from 118 KB to 144 KB of 196 KB over six loads on the badge. That figure was the most since the start, not what is in use; the log has both now. On the PC, over the whole game in one run (32 levels, 26 of them with a saved game loaded: 58 loads), 90 KB are in use at first, 130 KB after two levels and 168 KB at the end, 174 KB at the most.
It grows by what stays once per name: settings for each soldier's number (`session0` to `session63`), the last 64 texts to the client, and the largest script so far. The same level again takes 0.7 KB more, not a new share. If it is ever full, the next blocks go to the engine's heap, and nothing stops.

What the step before took away (0.6 MB in `swf`, 0.4 in `dam`):

- Three pictures of letters, 128 KB each in 16 bits, that the player's side loads in each level. One was for a function that nobody calls; the other two are for the line "MISSION STATS" and for "please wait", and are now loaded when one of these is drawn.
- The table for the search of a way (`areaupdate`) was there twice in levels with wide enemies. One search runs at a time, so both share it (223 KB in `swf`), and its rows are 32 bytes, not 40.

Next, if a level needs it: the light maps are 16 bits, 32 KB each, and `dam` has 127 of them, 4.0 MB. That is half of its textures.

What made room, on top of the scout's cuts:

- The map in short forms, planes and visibility once (`tr_bsp.c`, `cm_load.c`).
- `client_t` split: only the player has the network part. `sv_maxclients` is the number of characters in the map and two (`SV_CountCast()`), as each soldier is a client. Records of the game, the server and the player's side go by that number.
- The game's own pool (`g_mem.c`) and the animation tables take what a level asks for, not a fixed 2.5 MB.
- Lists of paks and shaders by hash; the texts of the shaders are in a file on the card (`cache/shaders.txt`).
- Poses of the soldiers: 512 KB of pages from the card (`tr_pose.c`). The file is never read whole.
- Sounds: 800 KB of pages from the card (`snd_mem.c`).
- Route caches at most 512 KB. Routes of the wide enemies only in the seven levels that have them (`rt_large`).
- The hunk is one pool of 8.5 MB (`RT_HUNK_MB`); what is over goes on in pieces of the heap, so a level takes what it needs.

Not in these figures: the names in the pak (40 KB for `escape1`, 130 KB for all levels), headers and gaps of the heap on the badge, a USB keyboard or pad.
Elite Force's table was 1.3 MB too hopeful on the badge. 0.77 of that is explained: with `num_fbs = 1` `tpk_display` made a second buffer of its own (see "Lessons"). The other half MB is not explained. If it is there here too,
`escape1` has 1.1 to 2.0 MB free in play: near the stop rule of 1 MB.

Measured since then: the second build had 1,616,388 bytes free at the lowest on the badge (1.5 was the estimate). The third build over a whole run on the PC (new game, four levels, loads): 29.4 at the highest in `escape1`, and no growth from level to level.

## Sound

`village2` has more looping sounds in reach at one place than a pool holds (9 MB as the original keeps them). Now every sound is played from pages of the card (measured on the PC, 62 s of walking):

| Cache | Reads | Most in a second |
|---|---|---|
| 1600 KB | | 7 (56 KB) |
| 800 KB (chosen) | 60, 442 KB | 7, at most 5 in one picture |
| 400 KB | 61, 446 KB | |
| 800 KB, another place every half second for 89 s | 329, 2438 KB | 15 |

`tools/check-sounds.py`: 66 of 1331 sounds against the originals: 14.7 dB the worst, 26.3 the median. Nobody has listened to them.

## The game's tick

Measured on the PC, with the badge's caches simulated (`tools/lines.sh`, `host/ticks.c`); "lines" are lines of the L2 cache from PSRAM, instructions are x86:

| A tick of | Lines (most) | Instructions |
|---|---|---|
| Elite Force, `borg1` | 4,700 (4,810) | 510 k |
| RTCW, `escape1`, three soldiers fight, before | 9,602 (15,740) | 942 k |
| the same, after | 4,941 (9,949) | 692 k (most 1,618 k) |
| `escape1`, nobody fights, before / after | 8,110 / 3,864 | 600 k / 397 k |

The lines with three soldiers are the mean of 779 ticks; the instructions are from a shorter run of 350. What changed: the fields that every entity is asked for lie side by side at the end of its shared part and the start of the rest, on cache lines (`g_public.h`, `g_local.h`); the boxes for the search by
place are in one table (`sv_world.c`); scripts run only for entities that have events (`g_main.c`); route entities have a table of flags. A tick on the badge: about 5 ms, 10 at worst (**estimated**).

## Speed

`escape1` on the badge, pictures a second, all **measured** (2026-12-29 and 2026-12-30). The estimate for the second build was right or too low:

| Part | First build, median | Second, median | Second, slowest tenth | Estimate for the second |
|---|---|---|---|---|
| scene1 | 8.9 | 12.0 | 10.8 | 10 to 13 |
| scene2 | 8.6 | 12.3 | 10.7 | 10 to 13 |
| cell | 13.3 | 29.2 | 12.9 | 20 to 30 |
| wall | 14.4 | 28.2 | 18.1 | 25 to 30 |
| wall_fight3 | 10.5 | 20.7 | 13.2 | 16 to 20 |
| rooms | 12.7 | 28.2 | 22.5 | 15 to 22 |
| rooms_fight3 | 10.2 | 18.6 | 10.9 | 14 to 17 |
| rooms_fight5 | 7.7 | 12.5 | 9.0 | 11 to 14 |
| rooms_fight5 without the light of shots | - | 14.8 | 11.7 | - |
| cells | 8.9 | 13.9 | 11.1 | 13 to 18 |
| roof | 10.2 | 18.0 | 11.7 | 14 to 18 |

No triangles dropped, no late refresh, free internal RAM 52,315 at the lowest. The picture is readable, the red bar is gone and the soldier's back looks right.

In the first build a tick with three fighting soldiers took 6.0 ms in the mean and 8.3 at most, with four or more 9 to 10 and at most 15.0. Waiting was 1 to 3 ms.
Elite Force, the same engine family, has medians of 13 to 19 in its seventh build.

What was wrong, and what changed:

- **The sky.** Wolfenstein's sky is a room of its own that was drawn over the whole picture before the level: 40 to 65% of the pixels indoors, all of them hidden afterwards. It also emptied the store of textures and made the engine mark all leaves twice a picture. Now `RE_RenderScene()` puts that scene aside,
  and the back end draws the level's opaque part, then the sky where the depth is still empty (`sgl_behind()`; `keep` in `raster.c` holds the level's depth of a band), then the rest.
- **The light of shots** went through the slow loop, because its 16x16 picture was packed to 4 bits. Textures of 16x16 and less are not packed now.
- Together: 34.8 to 14.0 million RISC-V instructions of drawing a picture, the mean of 11 pictures of the tour (measured in `tools/raster/price.sh`); with three soldiers at the wall 56.3 to 11.3.
- Lines of cache a picture in the wall fight, both cores' work but without the server: 31.7 k to 22.0 k; a tick: 4.8 k to 3.4 k (PC, `tools/lines.sh`). `gentity_t` has what each tick reads in one line, `svEntity_t` is 64 bytes, the settings are looked at only after one changed (`cvar_changes`), looping sounds have a bit each.
- `ri.ftol()` was a call through a pointer for each colour of each vertex, 1.1 of about 10 million x86 instructions of the engine; now a cast.
- 372 more functions run from PSRAM: all that run in 1% of the tour's 1,700 pictures or more (`tools/calls.sh`, 432 KB in all). Of what runs in half of the pictures only 6 KB still comes from flash.

What a smaller picture or simpler light would give (**estimated**): 320x192 takes about a third off the drawing. That helps the scenes and quiet rooms, and hardly the fights, where the engine's core is the slower one now. The run has a part without the light of shots (`rooms_fight5_nolight`) to measure that.
The log has the split of the engine's core for each measured part: tick, rest of the server, cgame, front end, sorting, back end with the GL layer, soldiers' skin, sound, drawing with waiting (`ef_part()` in `port/ef_ticks.c`).

Builds 3c and 4 on the badge, **measured** 2026-12-30 (median, slowest tenth):

| Part | Median | Slowest tenth |
|---|---|---|
| `escape2` | 30.1 | 16.2 |
| `escape2`, three soldiers | 15.5 | 10.1 |
| `tram` | 41.2 | 29.8 |
| `escape1`, three soldiers | 21.4 | 11.3 |
| `escape1`, five soldiers | 14.9 | 9.9 |
| `dam`, a walk | 14.3 | 8.1 |
| `dam`, five soldiers | 15.7 | 11.3 |

**All figures of builds 1 to 4 are without the sound.** A run by script set the speaker to 0, and `ef_snd.c` then stood still, so nothing was mixed and no sound was read from the card. A player with sound has a little less. From milestone 5 on a script mixes as in play, also when it is silent, and the report has the sound's figures.

Loading on the badge: 16 s for `escape1` from a new game (13.2 by script), 13.0 for `dam`, 10.7 for `escape2`, 11.0 for `tram`, 9.4 for a saved game of another level and 1.0 for one of the same level.

Milestone 5 on the badge, **measured** 2026-12-30, with the sound mixed in all parts:

| Part | Median | Slowest tenth | Largest costs of the engine's core, ms a picture |
|---|---|---|---|
| `escape1`, music | 27.9 | 15.6 | GL 6.1, cgame 5.0, tick 3.7, sound 3.2 |
| `escape1`, five soldiers, music | 14.1 | 8.7 | **cgame 25.4**, GL 13.1, tick 12.2, sound 9.0 |
| `dam` | 13.8 | 8.1 | **cgame 29.6**, GL 10.8, tick 6.6, sound 4.3 |
| `swf` | 23.5 | 15.6 | cgame 4.8, tick 3.1, sound 3.0 |
| `swf`, five soldiers | 15.3 | 10.1 | **cgame 21.0**, sound 7.9, tick 7.2, GL 6.9 |
| `village1`, its scene | 10.7 | 9.8 | GL 23.8, cgame 10.9, tick 10.0 |
| `village1`, street | 16.0 | 10.7 | GL 12.7, cgame 11.6, tick 6.3 |
| `village1`, five soldiers | 13.0 | 9.6 | cgame 15.9, GL 15.6, tick 9.6 |

No block of sound came too late; the least mixed ahead was 60 ms (`dam`). Ticks with four or more fighting: 8.0 ms in the mean, 11.9 at most. Loads: 11 to 14 s, a saved game of the same level 2.3 s.
In `escape1` and `swf` the player held no gun in that run: the scene at the start of the level took it away after the script had chosen it. So those fights are without the player's shots, and the save in the middle of a reload was not tested there. The script has `skip` and `weapon` for this now.

**The player's side (cgame) was the largest cost in `dam` and in fights.** Milestone 6 does less for the same answers (PC, x86 instructions of the cgame part a picture; the badge's figures are in the next table but one):

| | Before | After |
|---|---|---|
| `escape1`, five soldiers | 3.37 M | 1.95 to 2.21 M (two runs) |
| `dam` | 1.55 M | 1.21 M |

- Marks (`tr_marks.c`): shadows are four marks for each soldier. A triangle with all points behind one plane of the mark is left out before it is cut (81% of them), and the tables for the cut are not zeroed.
- Moves against models (`CM_TransformedBoxTrace()`, `CG_ClipMoveToEntities()`): a model that the box of the move does not touch is left out before the brushes are looked at (96%).
- Paths of cameras (`splines.cpp`): each searchlight of `dam` added up the length of its path twice in each picture, 943 points in double, each point a block of the heap. The length is kept, and the walk goes on from the last point: 729 lines of the cache a picture less.
- The mixer cleared 32 KB in each picture; now only what it fills.
- 39 more functions run from PSRAM.
- Proof that the answers are the same: a build with `-DRT_CHECK_CULL` gives the long answer too and compares. 393,000 triangles, 786,000 models, 36,900 boxes and 1,024 looks at a path in a fight in `escape1` and a turn in `dam`: 0 differ. Pictures cannot prove it, as two runs of one build differ too (`tools/same.sh`).

The log now has, for each part, also the instructions and the lines of code and data that came from PSRAM or flash, and the cgame's traces, marks and tags apart. That shows on the badge what the PC cannot.

Milestone 6 on the badge, **measured** 2026-12-30, 08:35 to 08:41, sound mixed, the player armed and shooting in the fights. "Waiting" is the engine's core waiting for the drawing:

| Part | Median | Slowest tenth | Milestone 5 | Largest costs of the engine's core, ms a picture |
|---|---|---|---|---|
| `escape1`, five soldiers | 13.8 | 9.5 | 14.1 | GL 12.6, tick 12.0, cgame 9.5 (+ traces 3.0, marks 3.3, tags 5.2), sound 9.0, other 8.5 |
| `dam`, no fight | 17.8 | 8.3 | 13.8 | waiting 18.3, GL 9.9, cgame 8.3, tags 7.0, tick 5.3, sound 3.6 |
| `swf`, five soldiers | 15.5 | 11.7 | 15.3 | waiting 12.0, cgame 8.6, sound 8.2, GL 7.7, tick 6.3 |
| `village1`, street | 16.9 | 10.9 | 16.0 | |
| `village1`, five soldiers | 12.8 | 9.6 | 13.0 | waiting 17.5, GL 15.6, tick 10.0, sound 6.9 |
| `crypt1` | 14.3 | 12.5 | | **waiting 39.6**, GL 6.5 |
| `crypt1`, five soldiers | 11.2 | 8.8 | | **waiting 29.8**, cgame 10.0, sound 8.8 |
| `crypt2`, and with five soldiers | 22.2, 17.8 | 15.8, 12.7 | | |
| `church`, and with five soldiers | 33.4, 18.3 | 17.6, 11.6 | | |
| `boss1`, and with five soldiers | 29.4, 23.0 | 16.9, 9.8 | | |

The player's side with its traces, marks and tags went from 25.4 to 21.0 ms in `escape1`'s fight and from 29.6 to 18.5 in `dam`. `dam` gained four pictures a second. **The fights did not get faster**, but they are not the same fights: in milestone 5 the player had no gun.
Four saved games, each compared with the player before it: 0 units away, the same weapon. No block of sound too late. `crypt1`'s fight is under the 12 pictures a second of the stop rule (median 11.2).

**After milestone 6: sound, tags, light of lamps.** The badge's figures are below. Each has a build that also does it the old way and compares; all 0 differences, over `escape1`, `dam`, `swf`, `village1`, `crypt1`, `crypt2`, `church` and `boss1`:

- Sound (`snd_mix.c`, `snd_adpcm.c`). Each picture mixes 0.15 seconds again, about 3,000 samples for each of about 15 channels in a fight, and decodes the new ones. The decoder started at the last mark each time, on average 508 samples back: now its state is kept. The decoded samples are in a ring and are not moved. The mixing takes eight samples at a time with the vector unit: 3.2 RISC-V instructions a sample (simulator, `tools/raster/test-sound.sh`; the C loop about 13, estimated from its code). `-DRT_CHECK_SOUND`: 20 million samples.
  The volume times 255 is made even for this. At the default (0.8) nothing changes; at some other settings the volume is 1/255 of the full range lower.
- Tags (`tr_animation.c`): the bones of the last eight soldiers are kept, not of the last one only. In a fight 12% of the calls need new bones, not 31%. The part for tags went from 0.46 to 0.40 M x86 instructions a picture, less than hoped. `-DRT_CHECK_BONES`: 318,000 bones. It takes 54 KB more.
- Traces of the server (`SV_Trace()`): entities are only looked for up to where the world stops the move; id's own comment says so, its code did not do it. `-DRT_CHECK_TRACE`: 80,000 traces.
- `crypt1` draws slowly because of its torches: id Tech 3 draws each surface that a lamp reaches a second time, 71,000 of 216,000 pixels a picture, one pixel at a time in the general loop. Now such triangles have a kind of their own, with the vector unit (`vec_light_p()`): 25.4 to 20.9 M RISC-V instructions of drawing a picture (simulator, five pictures of `crypt1`, the same pixels). `-DRT_CHECK_LAMP`: 25 million pixels.
- The address sanitizer over the same eight levels with this code: no finding (PC; the vector loops themselves are not in the PC build).
- Both vector loops have instructions that this port had not used on the badge before. So the app compares them with C once at the start, says `sound: vector code on` and `softgl: vector light on`, and stays with C when they differ.

Milestone 7, the build with these changes, on the badge, **measured** 2026-12-30, 09:32 to 09:38, with the script of milestone 6. Median, slowest tenth, and ms a picture of the engine's core:

| Part | Milestone 6 | Milestone 7 | Sound | Tags | Waiting |
|---|---|---|---|---|---|
| `escape1`, five soldiers | 13.8, 9.5 | 15.3, 9.9 | 9.0 to 5.5 | 5.2 to 4.4 | 3.5 to 4.0 |
| `dam`, no fight | 17.8, 8.3 | 17.3, 8.7 | 3.6 to 2.7 | 7.0 to 5.8 | 18.3 to 20.4 |
| `swf`, five soldiers | 15.5, 11.7 | 15.5, 11.4 | 8.2 to 5.3 | 4.6 to 4.0 | 12.0 to 14.2 |
| `village1`, street | 16.9, 10.9 | 16.9, 10.7 | 5.0 to 3.8 | 3.6 to 2.8 | 18.1 to 19.7 |
| `village1`, five soldiers | 12.8, 9.6 | 13.4, 10.0 | 6.9 to 4.3 | 5.5 to 4.4 | 17.5 to 18.2 |
| `crypt1` | 14.3, 12.5 | 15.6, 13.8 | 3.2 to 2.4 | 0.9 to 0.9 | 39.6 to 34.5 |
| `crypt1`, five soldiers | 11.2, 8.8 | 12.6, 9.2 | 8.8 to 4.3 | 4.5 to 3.9 | 29.8 to 27.4 |
| `crypt2` | 22.2, 15.8 | 24.8, 18.4 | 4.8 to 2.8 | 2.1 to 2.2 | 19.0 to 16.4 |
| `crypt2`, five soldiers | 17.8, 12.7 | 17.8, 13.3 | 4.6 to 3.0 | 3.8 to 3.2 | 23.3 to 22.3 |
| `church` | 33.4, 17.6 | 33.3, 18.6 | 2.9 to 2.1 | 0.8 to 0.7 | 14.4 to 14.5 |
| `church`, five soldiers | 18.3, 11.6 | 19.5, 13.4 | 5.5 to 3.5 | 3.6 to 3.1 | 17.4 to 15.6 |
| `boss1` | 29.4, 16.9 | 31.8, 18.5 | 3.8 to 2.7 | 0.8 to 0.8 | 18.7 to 17.2 |
| `boss1`, five soldiers | 23.0, 9.8 | 23.6, 11.1 | 5.4 to 3.7 | 2.4 to 2.1 | 18.7 to 16.6 |

The sound costs 25 to 50% less in all parts. Where the engine's core waits for the drawing (`dam`, `swf`, the street of `village1`) the time saved became waiting, and the picture is not faster. Both vector loops passed their comparison and are on. All medians are now over the 12 pictures a second of the stop rule; `crypt1`'s fight (12.6) is the slowest.
Four saved games compared: 1 unit away at most, the same weapon. No block of sound too late. Lowest free PSRAM 1.03 MB, while `crypt1` came after `swf`; lowest free internal RAM 46,535 bytes. The least in play is `swf`'s, 1.25 MB.

## The picture

- Too dark: no fault in the colours (badge and PC have the same mean), but no gamma at all. See "Decisions".
- A red bar at the lower right on the badge alone: the heat of the knife, 0 / 0 as an int. Repaired in `bg_pmove.c`.
- Pale green on a soldier's back: the light of the coat's own texture, at a quarter of its size and blurred by the full store. It is sharper with the larger store. A thin dotted line down the middle of the back is left: the dither reaches over the edge of a mirrored skin. `r_picmip2 1` would sharpen all skins and cost memory.
- Coarse steps in sky and walls: on purpose. Textures are half size in 4 bits, the picture has 16 bits, and the dither stands in for a filter.
- "godmode ON" comes from the test script.

## Loading

The second build took 89.7 s to load `escape1` on the badge, 12.2 s of it for 81 MB from the card. The rest was decoding pictures, packing them, and the same work twice.
Now the PC tool makes the pictures ready. On the PC the load reads 40.0 MB in place of 79.2, and 121 files are asked for in vain, not 14,718. On the badge: about 6 s for the card and 5 to 8 s for the rest (**estimated**), and then 60 pictures of the level behind the briefing.

On the badge the third build had `cutscene1` ready after 6.8 s (measured, 2026-12-30), and drew it at 14.1 pictures a second in the median, 11.8 in the slowest tenth, with 3.44 MB of PSRAM free.

## Saved games

- Ten places ("quick" and 1 to 9), `current` at the start of each level, and one for each level reached. 36 KB for `cutscene1`, 198 KB for `escape1`.
- A power cut: the game is written to `temp.svg`, its size is checked, the old file is renamed to `.bak`, the new one gets its name, the `.bak` goes. At a start `FS_RestoreSaves()` puts a `.bak` back when the new file is missing or not whole. The last 8 bytes are the size and a mark: a file without them is shown as "(damaged)", is never loaded and never takes the place of `current`. Tested on the PC with files cut by hand, not with a real cut.
- `SAVE_VERSION` 119: the records are not those of the PC game, so its saved games do not load. Saves of milestone 6 load in the build after it (tried on the PC with saves made on the PC: places 1, 2, 3, 5 and 8).

## The light of shots

It takes a sixth of a fight's picture on the badge (12.5 against 14.8 pictures a second with five soldiers, build 2). `R_ShotLightsFrame()` in `tr_scene.c` leaves it out when the mean of the last eight pictures or so is over 80 ms (`r_shotLightsMs`, 0: never) and four pictures had such light.
It comes back when the mean is under 48 ms, or two seconds after the last shot. Lamps and fires of the level always stay. Measured on the badge in build 4 with five soldiers: 14.9 pictures a second in the median and 9.9 in the slowest tenth, against 12.3 and 7.8 with the light always. It was left out once, for 109 pictures. `r_dynamiclight` is no longer kept in `wolfconfig.cfg`: a test script had left it at 0 there.

## The test runs

- `tools/build.sh`, then `EF_TOUR=<script>`: the scripts can press keys, move the mouse, use a made-up pad, wait for a scene or a level, and compare the player before a save and after its load. The orders are at the top of `port/ef_tour.c`.
- Runs of the third build, all on the PC, all without a fault, also with the address sanitizer: the whole way from the first menu with the keys alone, with the pad alone, with the mouse alone; `escape1` to `escape2` with health, weapon and ammunition kept; loads of the same level and of another; death and what follows; 20 seconds of each of the four levels with the nearest five soldiers called to a fight.
- Stop rules: free PSRAM under 1 MB in play; median under 12 pictures a second or slowest tenth under 7; a tick with three fighting soldiers over 30 ms.
- PSRAM too short: `r_picmip 2` in `/sd/rtcw/args.txt` (`+set r_picmip 2`) no longer helps, as the pictures come ready in one size.

- `run/milestone4` (script in `host/scripts/milestone4.txt`): `escape1` with five soldiers, once with the light of shots by itself and once always; then `dam` and `swf`, the two levels with the least room, each with a saved game. It needs one more file on the card, `main/pak1.pk3` (51.5 MB) with these two levels.

- `run/milestone5` (script in `host/scripts/milestone5.txt`): music, a voice and a fight with the sound on; the pad and the menu; a save in the middle of a reload; `escape1`, `dam`, `swf` one after another, as build 4 stopped; then `tram` to `village1` with a saved game there. It needs `main/pak2.pk3` (23.4 MB, `village1`) and `main/sounds2.bin` (7.0 MB, the sounds of `village1`, `dam` and `swf` that `sounds.bin` lacks).
  On the PC the whole script runs to its end without a BAD line, with the model of the badge's heap: free at the lowest in play 1.41 MB in `escape1`, 1.31 in `dam`, 1.18 in `swf`, 3.19 in `village1`, 5.54 in `tram`, and 0.95 for a moment while a saved game loads in `swf`. With the address sanitizer: the part of `escape1` and the part from `tram` on, no finding. The mission twice, and the runs by keys, pad and mouse, are good too.
- What a script changes is not written to `wolfconfig.cfg` any more (`ef_tour_keeps()`), and the speaker's level is not stored anywhere: up to 0.2.0 the port kit started it at 100 with each app, since 0.2.1 `app_main()` takes the launcher's.
- Two false alarms of the runs on the badge. "expect none; the menu is ingame": a picture to the card takes longer than the time between the lines of the script, so pressing B, letting go and looking all ran in one picture, and the menu had not seen the key. With `RT_SHOT_MS=900` the PC shows the same line. The clock now stands still during a picture to the card, and two pictures pass after each key.
  "ammunition 54898 (54962)": the count gave a round in the belt another weight than one in the magazine, so a reload of 32 rounds of the MP40 changes it by exactly the 64 that were seen. A reload that ended between the two looks explains it (concluded, not seen in the log). The count is now the plain sum, tested with a save in the middle of a reload.

- `run/milestone7`: the script and the files of milestone 6 with the build after it, so that its parts can be compared. It ran on the badge on 2026-12-30 to its end, without a BAD line.

- `host/scripts/whole-game.py [first [last]]` writes a script for the whole game or a part of it: each level from its briefing, a fight, a saved game made and loaded, and the event that ends it. With `INPUT=keys`, `pad` or `mouse` it uses this device alone and the game's own menu. Result in "The whole game".
- `run/milestone6` (script in `host/scripts/milestone6.txt`): the cost of the player's side again, and the levels of the second mission. It leaves eight saved games in places 1 to 8 (`escape1`, `dam`, `swf`, `village1`, `crypt1`, `crypt2`, `church`, `boss1`: the start of each level with all weapons), so that a person can go to any of them from the menu. `run/milestone6/play-list.txt` has ten minutes for a person. The other missions' files are in `run/milestone6/more`.
- The sanitizer over all levels from `crypt1` on, with the same script: one fault of the original (hits of the zombie), repaired.

## The whole game

All 32 levels ran in one go on the PC (2026-12-30), from "New game" to the credits and back to the first menu: 5 soldiers called to a fight in each level, a saved game made and loaded, no fault, and none that does not fit.
The most that a level needs, of the engine's 25.40 MB, with its saved game loaded once (MB, the PC's model; what is left over is in `docs/free.txt`):

| Files | Levels |
|---|---|
| milestones 3 and 5 (`pak0`, `pak2`) | `cutscene1` 17.33, `escape1` 24.00, `escape2` 20.69, `tram` 20.06 |
| milestones 5 and 6 (`pak2`, `pak3`) | `village1` 22.40, `crypt1` 21.40, `crypt2` 18.55, `church` 19.45, `boss1` 18.10, `cutscene6` 16.74 |
| `pak4` | `forest` 20.86, `rocket` 22.33, `baseout` 20.10, `assault` 23.47, `cutscene9` 16.72 |
| `pak5`, `swf` in `pak1` | `sfm` 20.63, `factory` 18.99, `trainyard` 20.26, `swf` 24.27, `cutscene11` 16.72 |
| `pak6` | `norway` 23.98, `xlabs` 21.74, `boss2` 18.38, `cutscene14` 16.72 |
| `pak7`, `dam` in `pak1` | `dam` 24.30, `village2` 23.14, `chateau` 22.78, `dark` 23.85, `dig` 22.34, `castle` 21.36, `end` 21.85, `cutscene19` 18.62 |

The tightest are `dam` (1.10 MB left at the lowest), `swf` 1.13, `escape1` 1.40, `norway` 1.42, `dark` 1.55 and `assault` 1.93. A player who opens much and fights long may need a little more than five soldiers and a turn do.

The first two missions (`cutscene1` to `cutscene6`, ten levels) also ran three more times: with the keys alone, with a pad alone and with a mouse alone (Escape opens the menu there), from "New game", through each briefing and scene, with each saved game made and loaded in the game's own menu. Health, weapon and ammunition were the same after each load. "Leave" in the first menu (keys) and "Leave Wolfenstein" in play (pad) end the program on the PC. On the badge that is `Sys_Quit()` and a restart to the launcher, the way that each run by script ends; choosing it in the menu was not tried there.
A card without the files of the next mission stops with "The level forest is not on the card" and shows the first menu; the saved games stay.


The way from level to level is the game's own event at the end of each level, set off by the script. Nobody has walked these levels to their ends yet, on the PC or on the badge.

## 0.1.0

`tools/getengine.sh` fetches iortcw at 438e7d4 and puts `patches/engine.patch` on it. The release differs from the test build of the same source in `sdkconfigs/release` and `EF_RELEASE`: no log, no console, no runs by script, no heartbeat.

- **The files for the card from the original files** (PC, 2026-12-30): `tools/convert.py` made the same four files each time from the Steam edition, byte by byte, also from a folder with all names in capitals, called after GOG. That folder held links to Steam's files: **GOG's own edition was never here and is not tested**. They are also the same `textures.bin`, `sounds.bin` and `sounds1.bin` as on the badge's card. 41 s on two cores of a PC, 750 MB of memory at the most, 679 MB written.
  The card of the test builds has the levels in eight paks: 2,109 files with the same content as in the one `pak0.pk3`, which has 50 more (paths for large soldiers in levels without them; no level asks for them).
- **The whole game once more** (PC, 2026-12-30), with this code and the four files of the converter in place of the eight paks: all 32 levels from "New game" to the credits, 26 saved games made, loaded and compared, no fault.
- **Saved games**: folder (`/sd/rtcw/main/save`) and `SAVE_VERSION` are those of the test build. Places 1, 2, 3, 5 and 8 of milestone 6, made on the PC, load. Not tried: saves made on the badge.
- **Build**: a fresh clone with `tools/getengine.sh` and `make release` gives an app of 2,266,832 bytes. The release binary was started on the badge on 2026-12-30 and then played by hand there: "runs (pretty good)". The build is reproducible: a second one of the same folder differs only in the version text (`git describe`; "1" before the first commit) and the checksums that follow from it.

## 0.2: fog and the film

### Fog

The game has two kinds. **By distance** (`GL_FOG`), set by the sky shader or by the level's script (`R_SetFog()`): linear in `dark`, `dig` (0 to 2400), `norway` and `tram` (0 to 2700), exponential in nearly
all others, from .001 a unit in `village1` over .000375 in `escape1` to .00002 in `boss2`, `xlabs` and `assault`. **Volumes** (`RB_FogPass()`): `boss2`, `castle`, `church` (3), `crypt1` (3), `crypt2` (7), `dam`,
`dig`, `escape1` and the scenes 1, 6, 9, 11, 14 and 19. 0.1.0 had no fog by distance, and drew the volumes from a picture of 4 bits.

- **By distance**: once over the picture, from the depth of each pixel, after all that hides what is behind it (`sgl_fog()`, `RB_FogOver()`). A table gives the part of the fog for 1024 depths and is kept from picture to picture. Tiles that are too near
  are left out, tiles where the fog is nearly the same everywhere get one value. Eight pixels at a time with the vector unit; `vec_test.c` compares it with C at the start and logs "vector light on, fog on".
- **What is drawn after it** (glass, smoke, trees, decals) gets the fog at its corners. In thick fog that is not enough for a tree that is black at its trunk and see-through at its edge: it is drawn a second time as a
  veil in the fog's colour, with the alpha of its texture. The veil is left out where the fog is so dark or so thin that nobody sees it (`THICK`).
- **Volumes**: the length of the way through the fog comes from the corners as before; the curve is now a table of 257 values (`sgl_fog_curve()`), not a picture.
- The last bits are a pattern of 4x4 (dither), of the empty picture too: a fog that ends in the clear colour would show an edge.
- **Far away**: behind the end of a linear fog all has the fog's colour, so whole parts of the level are left out there (a fifth plane of the view, `tr_main.c`). The original does the same with its far plane, triangle by triangle.
- The sky: the original draws fog on it as at the distance of its box (`sgl_fog_sky()`), but not on sky shaders with `nofog` (`boss1`).
- **The reference** is iortcw at the same commit, built for the PC with Mesa's software OpenGL. `host/views.c`, built into both, makes pictures from the same places (`RT_VIEWS`). 27 levels, 4 to 6 places each, compared by eye: the fog has the same place, colour and strength. Known differences: our picture is brighter in general, as in 0.1.0
  (the reference runs in a window, without the doubled light of the original's full screen); dark walls are a little greener (565 cuts the last bits down); the line of trees in `dam` can be seen against its sky.
- Not compared: fog under water, smoke in fog, the change of the fog by a script while playing (`target_fog` in `tram` and `boss2`). They ran in the test of the whole game.

**What it costs** (measured in the simulator of the badge's processor: the drawing of a picture on both cores together, M instructions, mean of the 4 to 6 places in a level; `tools/raster/price.sh`). "Off" is 0.2 with the menu's fog off, which leaves out the volumes too; 0.1.0 always drew those.

| Level | Fog on | Off | 0.1.0 | On against off | On against 0.1.0 | Worst place against 0.1.0 |
|---|---|---|---|---|---|---|
| `assault` | 15.5 | 15.1 | 15.0 | +3% | +3% | +6% |
| `baseout` | 14.2 | 12.7 | 12.6 | +12% | +13% | +25% |
| `boss1` | 17.4 | 17.2 | 17.1 | +1% | +2% | +4% |
| `boss2` | 20.4 | 19.6 | 20.4 | +4% | -0% | +1% |
| `castle` | 16.4 | 14.3 | 16.5 | +15% | -1% | +1% |
| `chateau` | 14.0 | 12.6 | 12.6 | +11% | +11% | +23% |
| `church` | 19.5 | 18.8 | 19.9 | +4% | -2% | +0% |
| `crypt1` | 20.7 | 17.4 | 19.2 | +19% | +8% | +15% |
| `crypt2` | 12.9 | 11.2 | 12.4 | +16% | +4% | +22% |
| `cutscene1` | 17.2 | 12.7 | 18.6 | +36% | -7% | +5% |
| `dam` | 18.2 | 16.3 | 16.5 | +12% | +10% | +32% |
| `dark` | 25.3 | 25.7 | 26.0 | -1% | -3% | +0% |
| `dig` | 14.4 | 13.1 | 13.9 | +11% | +4% | +6% |
| `end` | 19.8 | 19.4 | 19.2 | +2% | +3% | +5% |
| `escape1` | 24.9 | 22.3 | 24.3 | +12% | +3% | +10% |
| `escape2` | 11.2 | 10.3 | 10.3 | +9% | +9% | +12% |
| `factory` | 9.3 | 9.1 | 9.1 | +3% | +3% | +24% |
| `forest` | 30.5 | 30.2 | 30.1 | +1% | +1% | +2% |
| `norway` | 10.0 | 9.3 | 9.7 | +7% | +3% | +7% |
| `rocket` | 12.4 | 11.6 | 11.6 | +7% | +8% | +12% |
| `sfm` | 12.2 | 11.7 | 11.6 | +4% | +5% | +9% |
| `swf` | 10.5 | 9.7 | 9.7 | +8% | +9% | +13% |
| `trainyard` | 14.7 | 14.0 | 13.9 | +5% | +6% | +10% |
| `tram` | 11.6 | 10.7 | 11.1 | +8% | +5% | +6% |
| `village1` | 10.3 | 9.6 | 9.6 | +7% | +8% | +12% |
| `village2` | 9.5 | 9.5 | 9.5 | +0% | +0% | +0% |
| `xlabs` | 15.7 | 15.8 | 15.6 | -1% | +1% | +2% |

This is the drawing alone; the game's tick and the list of the picture come on top and do not change, so the loss in pictures a second is smaller. More than 10% of the drawing against "off": `baseout`, `castle`, `chateau`, `crypt1`, `crypt2`, `cutscene1`, `dam`, `dig`, `escape1`. So the menu has a row, "Sound and picture", "Fog". In `dark` the fog is a gain, for less of the level is drawn (5.1 thousand cache lines instead of 6.3).

**On the badge** (2026-12-30, by script, the same turn on the spot and then a fight; median pictures a second, and the slowest tenth):

| Level | Turning, fog on | Off | Fight, fog on | Off |
|---|---|---|---|---|
| `crypt1` | 15.8, 13.0 | 16.4, 14.7 | 14.1, 13.1 | 14.7, 13.0 |
| `crypt2` | 27.0, 18.5 | 28.5, 19.5 | 22.0, 20.0 | 22.4, 20.6 |
| `dam` (no soldier fought) | 20.7, 8.6 | 21.0, 9.0 | 27.4, 23.8 | 27.2, 24.2 |

So fog costs 0 to 5% of the median there, in the levels where the drawing alone costs 12 to 19% more. The view is not the same to the pixel in both parts, so 2% means nothing. `dam`'s slow tenth is as slow without fog. The other levels of the script did not run: see "Too few places for open files".

### The film

- Of the films in the game's files only three are of the single-player game: `video/wolfintro.RoQ` (512x256, 24 pictures a second, 172.6 s, 55.6 MB) and the loops behind two menus, `menu.roq` (4.9 MB) and `menu2.roq` (7.6 MB). The original plays the
  first at every start of the program, before the menu, not at "New game". Here: at the first start with the film on the card, and then from the menu, "Film".
- The menu loops are left out. They would cost no memory while playing, but our menus are other ones with the game's still pictures, and each loop would read and decode all the time that a menu is open.
- **The file is copied as it is**, 322 KB a second, 575 KB in the busiest second. The engine's own decoder (`cl_cin.c`) is fast enough, so the converter need not make it smaller.
- Drawing: the original makes a texture of each picture, and ours can be 256 pixels wide at the most. `sgl_film()` instead makes the picture smaller straight from the decoder's 32-bit buffer into the bands, on both cores: 400x169 in the middle of the screen, the proportions of the original (640x270 on a screen of 4:3). `r_gamma` is worked into the colours of the film.
- **The sound is the clock**: a picture is due when the sound that came with it is heard. The film brings the sound of its first 8 pictures at once, 333 ms, which is the reserve for a slow read. If the sound ever runs out, the rest of the film is later by the same time.
  Measured on the PC over the whole film: 4142 of 4142 pictures shown, the sound equal to `ffmpeg`'s from beginning to end, and at 21 places the picture 33 to 72 ms behind the sound (at 3 of them the picture stands still, and its number cannot be told).
- Price of a picture, in the simulator of the badge's processor (`tools/raster/film.sh`): decoding 2.0 M instructions and 7.9 thousand cache lines in a usual second, 2.3 M in the busiest; drawing 5.8 M on both cores together. The estimate from that was 9 ms for decoding.
- **On the badge** (2026-12-30, the whole film): 4128 of 4142 pictures shown, the sound came too late once. Reading 4.2 ms a picture, at most 88.7; decoding 20.5 ms, at most 70.2; of the 41.7 ms that a picture has. So the estimate for decoding was less than half of the truth.
  The screen is drawn about 50 times a second, so most pictures of the film are drawn twice, at 12 to 14 ms on each core. To draw only the new ones may save some of the 14 that were left out; not tried.
- Memory: 3.2 MB while it plays, 8.8 MB stay free (PC, the badge's heap). All of it is free again afterwards.
- A film that was only copied in part ends where it ends, and the menu comes (tried with the first 3 MB).
- Skipping was tried with Space, Enter, Esc, a click, A, B and Start of the pad and the power button (PC).

### The start and what ends it

Port kit v0.3.0 (`tpk_start.h`): each step of the start has a name in RTC memory and a time limit. After a step that hangs, a crash, or a game that stands still for 60 s (the stall detector, which needs `CONFIG_FREERTOS_USE_TRACE_FACILITY` and was
off in the release of 0.1.0), the next start only writes `/sd/rtcw/crash.txt` and goes to the launcher. The kit's entry point (`CONFIG_TPK_START_ENTRY`) took the place of our own `main/entry.c`.

| Step | Limit | Measured on the badge (0.1.0's test builds) |
|---|---|---|
| `settings`, `badge` (twice), `card` (each try), `report` | 20 s, the kit's | 3.0 s all together, from the app's start to the first line of the log |
| `engine`: its task, the input | 20 s | 0.1 s |
| `packs`: `Com_Init()` with the packs, the sound and the renderer | 30 s | 8.5 s, to the first picture, with eight packs |
| `first picture`: the menu, the film, or a level that `args.txt` names | 45 s | a level loads in 14.1 s at the most (`swf`) |
| `message`, then `question`: no game data, or the engine gave up | 20 s, none | waits for the player |

The first picture ends the start. A level that is chosen in the menu loads after that, under the eye of the stall detector: each line that the engine prints counts as progress. Not tried on the badge with this game; the kit's example passed there with a good start, a hang, a crash and a stall.

### Too few places for open files

`chateau` did not load on the badge with 0.2's test build (2026-12-30): "The poses of models/players/eliteguard/body.mds are not on the card as they should be". `ef_card.c` had 8 places for files that stay open. The card of the test builds
has 8 paks and 5 `.bin` files; the `.bin` files and `cache/shaders.txt` take 6 places, and each pak with a soldier of the level takes one more. 0.1.0 has the same table.

Measured on the PC, all 32 levels, with 20 places:

| Files on the card | Places that a level needs |
|---|---|
| the four of `tools/convert.py` | 5 in every level at the most: 0.1.0 is not hit |
| the 13 of the test builds | 10: `boss2`, `dark`, `end`; 9: `castle`, `chateau`, `cutscene11`, `dig`, `factory`, `norway`, `village2`, `xlabs`; 7 or 8: the other 21 |

Now there are 20 places (3 KB of PSRAM more), and the message names the cause: no place, cannot open (with the errno), or compressed in its pak. The engine holds each pak open once more, and opens some once more for music and speech. The most in the run of the whole game was 25 paks and `.bin` files at one time, looked up five times a second; with `shaders.txt` and the log that is 27 of the 32 that the mount allows.

The PC did not see it for three reasons, all gone now: a pose that could not be opened came from a copy in memory without a word, `cache/shaders.txt` took no place, and the last run of the whole game had the converter's files, not those of the badge's card.
`host/null.c` also sets the badge's limit for open files. With 8 places the PC stops at the same model as the badge. A script prints the open files of each level: "card: chateau: 9 of 20 files".

### Tests of 0.2 (all on the PC)

- The whole game by script, all levels and scenes with their 26 saves and loads, fog on: every save compared equal, no line with BAD. Two runs: with the converter's files and the film, and with the 13 files of the badge's card and its limit for open files. Least free in the badge's heap model 1.09 MB (`dam`, while it loads), 1.24 MB in play (`village2`); 5 KB less than 0.1.0 on average, 47 KB at the most.
- Saved games of 0.1.0 (made on the PC, five places) load.
- Without the film's file nothing changes: no row in the menu, no film at the start. With it: once at the first start, not at the second (seen by which file the program has open).
- Address sanitizer: film, skip, "New game", fog on and off, a fight of five, `crypt1`, `dam`, `tram`, `dark`: no fault.
- `SGL_CHECK` (each band drawn again without `hidden()`), all 27 levels: no pixel differs. It first told of differences in `chateau`, `escape1` and `trainyard`, but the check itself was wrong: without `hidden()` nobody keeps the table that `fog_over()` reads.
- The trace facility: its cost in speed cannot be measured on the PC. It adds counting to each switch of tasks, and the game has few. The badge must tell.

## 0.2.1: port kit v0.4.2

- **The volume at the start** is the launcher's (`tpk_audio_launcher_volume()`, read in `app_main()`). Up to 0.2.0 it was the kit's 100. The game never stored the speaker's level, so there is no old value to sort out.
  The mix is quiet. 121 s of a run by script on the PC (menu, first scene, `escape1`, a fight; effects 0.8, music 0.25, as the game sets them): median -34 dBFS for a second, the loudest tenth from -28, peak -7.4, no sample at the limit.
  The launcher at 70 is about 27 dB below the 100 of before. Whether that is loud enough has to be heard on the badge.
- **A run by script for this** (`autorun.txt` of the handover, 2 minutes): new game from the menu, first scene, `escape1`, a fight, a saved game made and loaded, "Leave Wolfenstein". On the PC with the badge's allocator and the files of the badge's card: to its end, no line with BAD, the player the same after the load.
- **A tap of a pad's button or a click**: nothing to change. `ef_pad_sample()` collects the pad's buttons every 10 ms in a task of its own, and `badge_hid_take_state()` gives every press and release of the mouse since the last look.
- **ESP-IDF stays at v6.0.2.** v6.1.1 takes about 11 KB more internal RAM in other ports. The least that this game had free on the badge is 34,295 bytes (0.2's test build, 2026-12-30), so about 23 KB would be left. Not built with v6.1.1.
  First bring the fixed part down: 306 KB of internal RAM is the app's own code and data.
- **On the badge** on 2027-01-01 with that script (test build 3c15603), to its end without a BAD line: median 27.5 pictures a second while walking and 22.0 in the fight, no block of sound too late, least internal RAM 35,175 bytes, the same player after loading, the launcher's volume read (97). The sound was off in the run. The release build was started and ran for 45 seconds.
- Sizes: app 2,288,672 bytes (0.2.0: 2,287,984), 608 bytes of internal RAM more by its sections (305,732 and 305,124).

## Open questions


- `keep` takes 25.6 KB of internal RAM; 46.5 KB stayed free on the badge in milestone 7. A USB pad and mouse take more.
- `village2`: the scripted walk takes another path in each build from picture 500 on, also between two builds of the same code. The cause is not known.
- Where 0.45 MB of the memory table goes on the badge.
- Do the poses and sounds come in time from the card? On the PC the first picture of a view asks for up to 92 pages of 8 KB in `escape1`, 173 in `dam`.
- The seam of the one panel buffer: how it looks while turning.
- What does fog cost on the badge in `chateau`, `dark`, `escape1`, `norway`, `village1`, `castle` and `swf`? See "0.2".
- `escape1`, `escape2`, `tram`, `village1`, `dam`, `swf`, `crypt1`, `crypt2`, `church` and `boss1` ran on the badge by script, all others on the PC only.
- The sound of the badge: music and voices were only heard as numbers on the PC (the music is the original's, correlation 0.998).
- A real pad and a real mouse on the badge.
- Checked: `escape1`, `swf`, `dam` and `village2` have the same pictures as before the changes within what two runs of one build differ (33 to 66 dB).

## Lessons for the skill

- With `num_fbs = 1` in the BSP's configuration, `tpk_display` before port kit v0.2.1 made a scratch buffer of 768,000 bytes, so the setting saved nothing. Take v0.2.1. Source: port-kit `tpk_display.c`. Badge: yes, the first build with a wrapper that did the same. Belongs: display.md.
- Count the pixels by kind of state, not only the triangles. In RTCW 40 to 65% of the pixels indoors were a sky that the level then hid: id Tech 3's portal sky is a scene of its own, drawn first and over the whole picture. Draw it after the opaque part of the level, where nothing was drawn. Source: `tr_scene.c`, `raster.c`, `-DSGL_PATHS`. Badge: no. Belongs: symptoms/6-slow.md.
- Small clamped pictures (the light of shots) must not be packed to 4 bits: their edge is then no longer zero, and they fall into the slow loop. Source: `softgl.c`, `g_TexImage2D()`. Badge: no. Belongs: symptoms/6-slow.md.
- A game that relied on the monitor's gamma is too dark. Work the gamma into textures and light at load, before the colours lose bits: no cost in play. Source: `tr_bsp.c`, `tr_light.c`, `tr_image.c`. Badge: no. Belongs: display.md.
- A float that is not a number, or is too large, gives another int on RISC-V than on x86: 0 / 0 becomes 0x7fffffff, not 0x80000000, so its low 8 bits are 255, not 0. A HUD bar was full on the badge alone. Source: `bg_pmove.c`, `PM_CoolWeapons()`. Badge: the fault yes, the repair no. Belongs: symptoms, wrong picture on the badge only.
- A cache of unpacked textures that is too small shows no error: textures get blurry and thin ones (wire) vanish. Compare once with a store of 16 MB on the PC. Source: `sgl_plat_store_kb()`. Badge: no. Belongs: display.md.
- `git -C <submodule>` works on the parent repository when the submodule has no `.git`. Look before a checkout there. Source: this port, no harm done. Badge: no. Belongs: delegation.md.
- A game may choose its settings itself after the first start and overwrite the command line: RTCW ran `highVidhighCPU.cfg`, which set `r_picmip2`, `r_lodbias` and the mode, and started the renderer a second time. Look for "will be changed upon restarting" in the log; here `com_recommendedSet 1` stops it. Source: `qcommon/common.c`, `Com_SetRecommended()`. Badge: no. Belongs: scaffold.md.
- A build script with a fixed `cd` to its repository writes there when it runs from a copy. Use `cd "$(dirname "$0")/.."`. Source: tanmatsu-eliteforce `tools/build-game.sh`. Badge: no. Belongs: delegation.md.
- Text files that a game reads whole and parses need a zero after them: with the block cut to the file's length two of 26 levels crashed (`chateau`, `trainyard`), 24 did not. Source: `g_script.c`, `ai_cast_script.c`. Badge: no. Belongs: symptoms/3-crash-at-load.md.
- In id Tech 3 the game asks all entities the same few questions in every tick. The fields for them side by side on cache lines, and the boxes for `SV_AreaEntities()` in one table, halved the lines of cache of a tick: 9,602 to 4,941. Source: `g_local.h`, `sv_world.c`, `tools/lines.sh`. Badge: no. Belongs: symptoms/6-slow.md.
- Measure fights with soldiers that really fight: standing where they stand was not enough, none of them saw the player (`aiState` stayed "relaxed"). The cheat `fight <n>` brings the nearest and lets them see the player. Source: `ai_cast.c`, `Cmd_Fight_f()`. Badge: no. Belongs: playtest.md, "Unattended runs".
- `syscall(SYS_perf_event_open)` in a 32-bit program counted nothing: the number came from the wrong table. It is 336 for i386. Source: `host/sample.h`. Badge: no. Belongs: diagnostics.md.
- Samples of a program are only good with the very file that ran: after a rebuild `addr2line` names other functions, and the list of functions for PSRAM is wrong without a warning. Source: `tools/hot-functions.py`. Badge: no. Belongs: diagnostics.md.
- Sounds need no pool: 800 KB of pages of ADPCM from the card served 9 MB of loops with at most 5 reads in a picture. Source: `snd_mem.c`. Badge: no. Belongs: audio.md.
- Big tables with start values land in internal RAM as `.data`, not in PSRAM as zeroed ones do. A table with 32 values and room for 1024 took 16 KB there. List them with `nm -S --size-sort` on the engine's library. Source: `msg.c`, `changeVectorLog`. Badge: no. Belongs: storage-memory.md.
- Ask the card for a file once. A game that tries five names for each picture (tga, jpg, in upper case, compressed) asked for 14,718 files that were not there; on a card each costs a walk through the folder. A list of what is in the paks, and names made right on the PC, left 121. Source: `ef_card.c`, `tools/convert.py`. Badge: no. Belongs: storage-memory.md.
- Decoding pictures was most of an 85 s load, not the card (12 s). Make them on the PC at the size, bits and gamma of the badge. Source: `tools/convert.py`, `tr_image.c`. Badge: the 85 s yes, the gain no. Belongs: sd-speed.md.
- Tables made shorter to save memory need the address sanitizer once: loops to the old constant were still in the saving, in the client's restart and in the level change. All ran without a crash before. Source: `g_save.c`, `cg_servercmds.c`, `sv_init.c`. Badge: no. Belongs: storage-memory.md.
- When a static pool of one module becomes heap blocks, look for pointers into it from other modules: RTCW's client keeps pointers to the game's animations, and the game alone restarts after each death. It crashed only at that load. Source: `ef_card.c`, `Keep_Alloc()`. Badge: no. Belongs: symptoms/3-crash-at-load.md.
- id Tech 3 replaces `current` with a chosen saved game before it looks at it. A damaged file then takes "Continue" with it. Write size and mark at the end, and look first. Source: `sv_ccmds.c`, `FS_SaveIsWhole()`. Badge: no. Belongs: storage-memory.md.
- A picture with one level only cannot fall back to a coarser one when the store of unpacked textures is full: menu letters became garbage. Keep some levels of these too. Source: `tr_image.c`, `R_UploadReady()`. Badge: no. Belongs: symptoms, wrong picture.
- `malloc(0)`, `calloc(n, 0)` and `realloc(p, 0)` give NULL on the badge (ESP-IDF's heap) and a block on a PC (glibc). Code that reads NULL as "no memory" then stops on the badge alone: `Z_Malloc: no memory for 0 bytes` at the first change of level, from `SV_InitReliableCommandsForClient(cl, 0)` for each soldier. Two repairs: ask for at least 1 byte in the engine's own allocators, and do not ask at all where nothing is needed, as those blocks were never freed. Source: `sv_init.c`, `common.c`. Badge: the fault and the repair, yes. Belongs: symptoms/3-crash-at-load.md.
- Make the PC build answer as the badge does where the two libraries differ. `host/stats.c` now gives NULL for 0 bytes to the code of the port, with a line that names the caller, and the sanitizer build does so with `-Wl,--wrap=malloc`. The fault of the badge came at once, at the same place. Source: `host/stats.c`, `tools/build.sh`. Badge: no. Belongs: diagnostics.md.
- A test script that sets a kept setting changes the next build's run too: `r_dynamiclight 0` went to `wolfconfig.cfg` on the card. Delete the file before a run, or do not keep such settings. Source: `tr_init.c`. Badge: likely, the card's file was not looked at. Belongs: playtest.md, "Unattended runs".
- Free memory is not enough: look at the largest free block after a level has gone. `escape2` had 7.4 MB free and could not get 0.9 MB, as small blocks that stay for good lay all over the room of the last level. Give those a small heap of their own (`multi_heap_register()` on one block), taken before the first level. Source: `ef_small.c`. Badge: yes, both; it needs the engine's own heap too, see that lesson. Belongs: storage-memory.md.
- Run the PC build over the badge's own allocator: `tlsf.c` of the ESP-IDF compiles on a PC as it is. In a 32-bit build, with the badge's free bytes, it showed the same free memory within 0.1 MB and the first crash at the same place, and a map of who owns the blocks between the holes. A count of bytes had said that all levels fit. Source: `host/heap.c`. Badge: compared with two runs; the least free memory was 950 KB in the model and 936 KB on the badge. Belongs: diagnostics.md.
- A level that loads alone proves little. Test level after level in one run, and the whole round twice. Source: `host/scripts/mission-twice.txt`. Badge: the fault came at the third level. Belongs: playtest.md.
- A fixed pool that a level does not fill is lost to all others: count it whole. A pool smaller than most levels need, with pieces of the heap for the rest, gave 4.5 MB at the start of a level. Source: `common.c`, `Hunk_AllocPiece()`. Badge: no. Belongs: storage-memory.md.
- The bot library of id Tech 3 loads the file of the ways, then makes a second copy without what it does not need. Both can be done while reading. Source: `be_aas_optimize.c`, `AAS_LoadLadders()`. Badge: no. Belongs: engines, id Tech 3.
- A place that is not the exact spot of a soldier may be inside a wall; the picture then lacks ceilings and looks like a fault of the renderer. Take the origins from the map's entities. Source: `run/milestone4` script. Badge: no. Belongs: playtest.md.
- Run each new level once with the address sanitizer: `dam` read one value past the end of two small tables while it joined curved surfaces, and the monsters of `swf` read past the end of a table of weapons. Both are faults of the original code. Source: `tr_bsp.c`, `R_StitchPatches()`; `bg_misc.c`, `weapAlts`. Badge: no. Belongs: engines, id Tech 3.
- Give the engine a heap of its own: one block with nearly all PSRAM, taken before it starts. In the system's heap 12.4 MB were free after two levels but only 1.5 MB in one piece, and the third level did not load, because some 20 KB of small blocks of others lay between the level's. A PC model with the engine's blocks alone does not show this; add somebody who takes 40 bytes at each twelfth request and it does. Source: `ef_heap.c`, `host/heap.c` (`RT_STRANGER`). Badge: yes, both. Belongs: storage-memory.md.
- The serial console loses lines during a load, the log on the card does not. The ERROR that explained a stop was only in `log.txt`. Read that one first, and repeat the last error in the last line of a run. Source: `ef_tour.c`, `ef_error_note()`. Badge: yes. Belongs: diagnostics.md.
- A test run that is silent because the volume is 0 may measure a game without its mixer. Look at what the sound code does at volume 0, and let a script mix always. Source: `ef_snd.c`, `fill()`. Badge: yes, both. Belongs: playtest.md, "Unattended runs".
- A script by the clock must not run several lines in one picture: after a slow write to the card all lines that became due ran together. Stop the clock during such work, and let two pictures pass after each key. Source: `ef_tour.c`, `settle`. Badge: yes, the false alarm and the repair. Belongs: playtest.md, "Unattended runs".
- When the sound's mixer is late, a ring plays old sound again. Count how far it has mixed, and play silence beyond that. Source: `ef_snd.c`. Badge: it ran, but no block was ever late there (least 60 ms ahead), so the repair was not needed. Belongs: audio.md.
- A test script must not count on the first row of a menu: a saved game of an earlier run puts "Continue" there. Choose a row by its name. Source: `ef_tour.c`, `choose`. Badge: yes, two false "BAD" lines. Belongs: playtest.md, "Unattended runs".
- Before you make a slow function faster, ask how many of its answers are "nothing". In id Tech 3's client 81% of the triangles for marks, 96% of the models in a trace and 98% of the soldiers' boxes were far away and cost the full way. A look at the box first took a third off the client in a fight. Source: `tr_marks.c`, `cm_trace.c`, `cg_predict.c`. Badge: yes, `dam` 13.8 to 17.8 pictures a second (milestone 6). Belongs: engines, id Tech 3.
- Prove a short cut by a build that also goes the long way and compares the answers, not by pictures: two runs of the same build already differ in up to 11% of the pixels. Source: `RT_CHECK_CULL`. Badge: no. Belongs: diagnostics.md.
- Return to Castle Wolfenstein's searchlights are camera paths: each added up the length of its whole path twice in every picture, in double, over some 900 single blocks of the heap. Look for sums over a list that does not change. Source: `splines.cpp`, `idSplinePosition::getPosition()`. Badge: yes, part of the gain in `dam` (milestone 6). Belongs: symptoms/6-slow.md.
- A scene at the start of a level takes the player's weapon away, and it starts later on the badge than on the PC. A test script must wait for the state that it needs (scene over, weapon held), not for a time. Source: `ef_tour.c`, `skip`, `weapon`. Badge: yes, both (milestone 6: armed in all five fights). Belongs: playtest.md, "Unattended runs".
- `new` in C++ files goes past a heap that is put in place with macros for `malloc()`. Give those files operators of their own. Source: `splines.cpp`. Badge: the fault yes (670 blocks in the system's heap), the repair yes (746 blocks after two levels in milestone 5, 92 in milestone 6). Belongs: storage-memory.md.
- When a figure in a log only ever grows, say if it is the most so far or what is in use now. Print both. Source: `ef_card.c`, "small blocks". Badge: no. Belongs: diagnostics.md.
- In a table of hits per attack, id's code looks into the table before it looks at the count: `zombieHitTimes[anim][3]` is one past the row, and for the last row past the table. The sanitizer saw it in `boss1`; `warriorHitTimes` has the same line. The original has the fault too. Source: `ai_cast_func_attack.c`. Badge: no. Belongs: engines, id Tech 3.
- A decoder that starts at the last mark for each picture throws away half the distance between two marks, for each sound. Keep its state where the last picture stopped. Source: `snd_adpcm.c`, `S_AdpcmRead()`. Badge: yes, with the vector mixing: sound in `escape1`'s fight 9.0 to 5.5 ms a picture (milestone 7). Belongs: audio.md.
- A mixer with volumes of 16 bits fits the P4's vector unit: `esp.vmul.s32.s16xs16`, `esp.vzip.32`, `esp.vadd.s32` add eight stereo samples in 23 instructions, the same to the last bit when the volume is even. Source: `snd_mix.c`, `S_PaintSamplesP()`. Badge: yes, equal to C there and on (milestone 7). Belongs: audio.md.
- A vector instruction that was never on the badge: compare with C once at the start, log one line, and keep C when they differ. The first run then cannot be spoiled by a wrong guess. Source: `S_PaintSamplesTest()`, `vec_test.c`. Badge: yes, both loops passed at the first run (milestone 7). Belongs: symptoms/6-slow.md.
- id Tech 3 draws every surface that a lamp reaches a second time, with the depth "equal". In a crypt with torches that was a third of all pixels, in the slowest loop. Give that pass a loop of its own. Source: `raster.c`, `KIND_LAMP`. Badge: yes, `crypt1` 14.3 to 15.6 pictures a second (milestone 7). Belongs: engines, id Tech 3.
- A check build that compares two ways must not write its result before the second way ran: the caller's `start` was the last result's `endpos`, and the check itself made the one difference that it found. Source: `sv_world.c`, `RT_CHECK_TRACE`. Badge: no. Belongs: diagnostics.md.
- A test script has to have a gun in the player's hand before and after a change that is compared: milestone 5's fights were without shots, so its figures say nothing about milestone 6. Source: this file, "Speed". Badge: yes. Belongs: playtest.md.
- Build the release once from a fresh clone, with the script that fetches the engine, before the first push. The working tree had `main/ui/menudef.h` from an older copy by hand, outside the folder of the patch, and only the clean build missed it. Source: `tools/getengine.sh`. Badge: no. Belongs: release.md.
- Name a test folder for what is in it. A folder `gog` with links to Steam's files, made to try file names in capitals, was taken for GOG's edition hours later, and "both shops tested" stood in the README for a while. `ls -l` on the inputs before a claim about them. Source: this file, "0.1.0". Badge: no. Belongs: release.md.
- Look which core is the slower one in each place before saving time on the other: sound and tags took 2 to 4 ms less in `dam` and `swf`, and the pictures a second stayed the same, as the engine's core then waited longer for the drawing. Source: this file, "Speed", milestone 7. Badge: yes. Belongs: symptoms/6-slow.md.
- Keep the ELF of a release beside its binary before the build folder goes. It could be made again here only because the build is reproducible and the folder was the same; the version text from `git describe` had changed with the first commit and had to be put back (`version.txt`). The app's description in the binary has the ELF's checksum to compare with. Source: this file, "0.1.0". Badge: no. Belongs: release.md.
- Fog by distance does not have to be in every drawing loop. One pass over the depth, after all that hides what is behind it, costs the same for each picture, and tiles that are near cost nothing. Only what is see-through needs the fog at its corners. Source: `raster.c`, `fog_over()`. Badge: no. Belongs: engines, id Tech 3.
- A depth of 0 can be "far" or "nothing was drawn". A tile that is left out because its farthest depth has no fog must not be one with a hole: all trees in front of the sky lost their fog. Source: `raster.c`, `fog_over()`. Badge: no. Belongs: symptoms, wrong picture.
- To compare a software renderer with the original, build the original engine for the PC with Mesa's software OpenGL and put one small file into both that makes pictures from the same places. By eye, side by side, it showed four faults that no number did. Source: `host/views.c`. Badge: no. Belongs: diagnostics.md.
- Before you write a player for a film, price the engine's own decoder in the simulator. Here only the way to the screen had to change: the engine's went through a texture, and the software GL has none that wide. Source: `cl_cin.c`, `sgl_film()`. Badge: no. Belongs: engines, id Tech 3.
- Let the sound be the clock of a film, and look how much sound the file brings with its first picture: that is the reserve for a slow card. Source: `cl_cin.c`, `CIN_RunCinematic()`. Badge: no. Belongs: audio.md.
- Test the sound of a film by its place: write down what is heard, look for each second of it in the film's own sound, and for each picture in the film's pictures. The difference of the two is the fault that an ear would hear. Source: this file, "The film". Badge: no. Belongs: audio.md.
- Look in the code where the original plays its film. The task said "New game"; it is the start of the program. Source: `common.c`, `Com_Init()`. Badge: no. Belongs: engines, id Tech 3.
- A check that draws again without a shortcut must still keep up the tables that the shortcut kept, when something else reads them now. It told of faults in three levels that were its own. Source: `raster.c`, `SGL_CHECK` and `fog_over()`. Badge: no. Belongs: diagnostics.md.
- Port kit v0.3.0's limits for the start: name the engine's own start and the first picture as steps, with three to four times the measured time, end the start at the first picture, and give the message that waits for a key no limit. The engine's way to give up (`Sys_Error`) waits for a key in the start too. Source: `main/main.c`, `ef_fatal()`. Badge: no. Belongs: port-kit.md.
- A PC build that helps itself when a file cannot be opened hides the badge's fault. Let it fall back only for the one cause it was made for, count the same places, set the same limit for open files, and test with a copy of the very card that the badge has. Source: `ef_card.c`, `tr_pose.c`. Badge: yes, `chateau` on 2026-12-30. Belongs: diagnostics.md.
- An error text for three causes costs a round on the badge. Say which of them it was, with the errno. Source: `Card_Fault()`. Badge: yes, the same run. Belongs: diagnostics.md.
