#!/usr/bin/env python3
"""tools/views.py <logs with [view] lines>: median, slowest tenth and most of what a picture takes, a row a level; then what one soldier adds."""
import re, sys
def q(v, p): v = sorted(v); return v[min(len(v) - 1, int(p * len(v)))]
K = ['instructions', 'tris', 'verts', 'states', 'pixels', 'soldiers', 'vertices', 'bones']; every = []
print('%-11s %5s ' % ('', 'views') + ' '.join('%20s' % k for k in K) + '   (median / slowest tenth / most)')
def row(name, R): print('%-11s %5d ' % (name, len(R)) + ' '.join('%20s' % ' / '.join(('%.1f' if k == 'instructions' else '%.0f') % (q([r[k] for r in R], p) / (1000 if k == 'pixels' else 1)) for p in (.5, .9, 1)) for k in K))
for a in sys.argv[1:]:
    R = [{k: float(v) for k, v in re.findall(r'(\w+) ([\d.]+)', l)} for l in open(a, errors='replace') if l.startswith('[view]')]
    R = [r for r in R if all(k in r for k in K)]
    if R: row(a.split('/')[-1][:-4], R); every += R
row('all', every)
