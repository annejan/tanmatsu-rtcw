#!/usr/bin/env python3
"""tools/check-sounds.py <folder with the paks> <sounds.bin>: decodes every 20th sound of sounds.bin, from each of its marks, and compares it with its .wav."""
import array, glob, math, struct, sys, zipfile
IDX = [-1, -1, -1, -1, 2, 4, 6, 8] * 2
STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
def fnv(name):
    h = 2166136261
    for c in name.lower().rsplit('.', 1)[0].encode('latin1'): h = (h ^ c) * 16777619 & 0xffffffff
    return h
d = open(sys.argv[2], 'rb').read(); n = struct.unpack_from('<4si', d)[1]
heads = {h: (o, l) for h, o, l in struct.iter_unpack('<Iii', d[8:8 + 12 * n])}
wavs = {}
for p in sorted(glob.glob(sys.argv[1] + '/*.pk3')):
    z = zipfile.ZipFile(p)
    for m in z.namelist():
        if m.lower().startswith('sound/') and m.lower().endswith('.wav') and not m.lower().startswith('sound/music/'): wavs[m.lower()] = (z, m)
low, done, missing = [], 0, [w for w in wavs if fnv(w) not in heads]
for w in sorted(wavs)[::20]:
    if fnv(w) not in heads: continue
    z, m = wavs[w]; b = z.read(m); at = 12; fmt = pcm = None
    while at + 8 <= len(b):
        k, s = struct.unpack_from('<4sI', b, at)
        if k == b'fmt ': fmt = struct.unpack_from('<HHIIHH', b, at + 8)
        if k == b'data': pcm = b[at + 8:at + 8 + s]; break
        at += 8 + s + (s & 1)
    if fmt[1] != 1 or fmt[2] != 22050: continue
    x = array.array('h', pcm[:len(pcm) & ~1]) if fmt[5] == 16 else array.array('h', [(v - 128) << 8 for v in pcm])
    o, l = heads[fnv(w)]; y = []
    for c in range(0, l, 4064):
        r = d[o + c // 4064 * 2048:][:2048]
        for q in range(4):
            v, i = struct.unpack_from('<hb', r, q * 4)
            for e in r[16 + q * 508:16 + (q + 1) * 508]:
                for t in (e >> 4, e & 15):
                    s = STEP[i]; g = (s >> 3) + (s if t & 4 else 0) + (s >> 1 if t & 2 else 0) + (s >> 2 if t & 1 else 0)
                    v = max(-32768, min(32767, v - g if t & 8 else v + g)); i = max(0, min(88, i + IDX[t])); y.append(v)
    k = min(len(x), l); sig = sum(a * a for a in x[:k]); err = sum((a - c) ** 2 for a, c in zip(x[:k], y)); done += 1
    low.append((10 * math.log10((sig + 1) / (err + 1)), w, len(x) - l))
low.sort()
print('%d sounds in the paks, %d without an entry, %d compared: signal to noise %.1f dB at worst (%s), %.1f in the middle; most samples lost at the end: %d' % (len(wavs), len(missing), done, low[0][0], low[0][1], low[len(low) // 2][0], max(v[2] for v in low)))
if missing: print('no entry:', missing[:9])
