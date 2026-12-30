#!/usr/bin/env python3
# whole-game.py [first level [last]] > <script>: from the first menu through all levels in the game's order, for one run on the PC (EF_TOUR).
# Each level: the briefing, its first scene skipped, a turn with soldiers around, a saved game loaded, and the event that ends the level.
# INPUT=keys, pad or mouse: with this device alone, and each saved game made and loaded in the game's own menu.
import os, sys
END = [l.split(':') for l in '''cutscene1: escape1:endmap escape2:endmap tram:endmap village1:endmapb crypt1:endmap crypt2:endmap church:endmap boss1:endmap2 cutscene6:
forest:exitmap rocket:endmap baseout:endmap assault:endnow cutscene9: sfm:realend factory:endmap trainyard:endmap swf:endnow cutscene11: norway:endmap xlabs:endmap
boss2:endmap cutscene14: dam:endmap village2:endmap chateau:endmap dark:endmap dig:endmap castle:endmap end:changelevel cutscene19:'''.split()]
names = [e[0] for e in END]
first, last = (sys.argv[1:] + ['cutscene1', 'cutscene19'][len(sys.argv) - 1:])[:2]
t = 0
def line(text, after=100):
    global t
    t += after; print(t, text)
device = os.environ.get('INPUT')
KEYS = {'yes': ('ENTER', 'A', 'MOUSE1'), 'skip': ('SPACE', 'B', 'MOUSE1'), 'menu': ('ESCAPE', 'START', 'ESCAPE'), 'down': ('DOWNARROW', 'DOWN', 'MWHEELDOWN')}
def press(what, after=100):
    k = KEYS[what][('keys', 'pad', 'mouse').index(device or 'keys')]
    if device == 'pad': line('pad ' + k, after); line('pad', 60)
    else: line('key ' + k, after)
def menu(rows, title, row):
    if device == 'mouse':
        press('menu', 300); line('expect ingame'); line('point %d' % rows); press('yes'); line('expect ' + title); line('point %d' % (title == 'load')); press('yes'); return
    """opens the menu in play, goes down to a title, and to a place there"""
    press('menu', 300); line('expect ingame')
    for _ in range(rows): press('down')
    press('yes'); line('expect ' + title)
    for _ in range(row): press('down')
    press('yes')
first_load = 1  # the menu stays on the row of the last time
def save_and_load():
    global first_load
    if not device: line('savegame slot1', 3000); line('remember', 600); line('loadgame slot1')
    else: line('+reload', 1500); line('-reload'); menu(2, 'save', 0); line('expect none', 1000); line('remember'); menu(3, 'load', first_load); first_load = 0
if first == 'cutscene1':
    print('map - 1800 2400'); line('point 0' if device == 'mouse' else 'choose New game', 400); press('yes'); line('expect skill')
    if device == 'mouse': line('point 1')
    press('yes')
else:
    print('map - 1800 2400'); line('spmap ' + first, 400)
for name, end in END[names.index(first):names.index(last) + 1]:
    if name.startswith('cutscene'):
        line('wait scene'); line('expect ' + name, 1000); line('memory ' + name); line('shot ' + name); press('skip', 1000)
    else:
        line('wait start'); line('shot %s-start' % name, 500); press('yes')
        line('skip'); line('wait play'); line('expect ' + name, 1000); line('god'); line('give all'); line('shot ' + name, 1000); line('fight 5'); line('+left', 500); line('+attack'); line('-attack', 4000); line('-left')
        line('memory ' + name); save_and_load(); line('wait gone'); line('skip'); line('wait play'); line('compare_items', 1900); line('memory %s-loaded' % name)
        line('god'); line('skip off'); line('event ' + end)
    if name != last or name == 'cutscene19': line('wait gone')
if last == 'cutscene19':
    line('ui', 3000); line('shot the-end'); line('key ESCAPE', 1000); line('ui', 1000); line('expect main'); line('shot last')
