#!/usr/bin/env python3
"""tools/same.py <folder> <folder>: how far the pictures of the same name differ: PSNR in dB, and the part of the pixels that differ by more than 2 steps."""
import glob, math, os, sys
a, b = sys.argv[1:3]; rows = {}
for p in sorted(glob.glob(a + '/*.ppm')):
    q = b + '/' + os.path.basename(p)
    if not os.path.exists(q): print('no', q); continue
    x, y = open(p, 'rb').read()[15:], open(q, 'rb').read()[15:]
    if x == y: r = (99.0, 0)
    else:
        d = [abs(i - j) for i, j in zip(x, y)]; e = sum(k * k for k in d) / len(d)
        r = (min(99.0, 10 * math.log10(65025 / e)), sum(k > 16 for k in d) / len(d))
    m, n = os.path.basename(p)[:-4].rsplit('_', 1); rows.setdefault(m, []).append((n, r))
for m, l in rows.items(): print('%-10s' % m, ' '.join('%s:%.0f/%.1f%%' % (n.lstrip('0') or '0', r[0], 100 * r[1]) for n, r in l))
