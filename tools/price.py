#!/usr/bin/env python3
"""tools/price.py [-f] <file of host/sample.h>...: instructions a frame by part of the program (-f: by function)."""
import collections, re, subprocess, sys
args = sys.argv[1:]; byf = '-f' in args; args = [a for a in args if a != '-f']
PART = [('tr_animation', 'soldiers (MDS)'), ('tr_cmesh', 'models MDC'), ('softgl/raster', 'raster'), ('softgl/', 'GL layer'), ('renderer', 'renderer'), ('botlib', 'botlib'), ('/icarus', 'scripts'), ('/cgame', 'cgame'), ('/ui', 'ui'),
        ('/game', 'game'), ('sp_bridge', 'bridge'), ('/cm_', 'collision'), ('/server', 'server'), ('/snd', 'sound'), ('libmad', 'sound'), ('/client', 'client'), ('/qcommon', 'common')]
for a in args:
    maps, hits = [], collections.Counter()
    for l in open(a):
        w = l.split()
        if w[0] == 'frames': n, total = int(w[1]), float(w[2])
        elif w[0] == 'map': lo, hi = (int(x, 16) for x in w[1].split('-')); maps.append((lo, hi, int(w[3], 16), w[6]))
        else: hits[int(w[0], 16)] += 1
    by = collections.defaultdict(collections.Counter); other = 0; base = {}
    for lo, hi, off, f in maps: base[f] = min(base.get(f, lo), lo)
    for h, c in hits.items():
        for lo, hi, off, f in maps:
            if lo <= h < hi: by[f][h - (base[f] if '.so' in f else 0)] += c; break
        else: other += c
    parts, funcs = collections.Counter(), collections.Counter()
    for f, hs in by.items():
        if '/lib' in f: parts['C library'] += sum(hs.values()); funcs[('C library', f.split('/')[-1])] += sum(hs.values()); continue
        ad = list(hs)
        out = subprocess.run(['addr2line', '-f', '-C', '-e', f] + [hex(x) for x in ad], capture_output=True, text=True).stdout.split('\n')
        for k, x in enumerate(ad):
            fn, src = out[2 * k], out[2 * k + 1]
            p = next((v for s, v in PART if s in src), 'other')
            parts[p] += hs[x]; funcs[(p, fn)] += hs[x]
    s = sum(hits.values())
    print('%-28s %6.2f M a frame: ' % (a.split('/')[-1], total) + ', '.join('%s %.2f' % (p, total * c / s) for p, c in parts.most_common()))
    if byf:
        for (p, fn), c in funcs.most_common(int(__import__("os").environ.get("TOP", "30"))): print('   %6.3f %-10s %s' % (total * c / s, p, fn))
