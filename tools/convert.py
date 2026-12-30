#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-3.0-or-later
"""convert.py <folder of the game> <folder for the card>

Makes the files for the badge's SD card from your own copy of Return to Castle Wolfenstein, from Steam or from GOG.
It needs Python 3 with numpy and Pillow, and nothing else of this repository. The game's folder is only read.

  <card>/rtcw/main/pak0.pk3      levels, models, scripts, without compression
  <card>/rtcw/main/textures.bin  all pictures, ready to draw
  <card>/rtcw/main/sounds.bin    effects and voices, a quarter of their size
  <card>/rtcw/main/sounds1.bin   the music
  <card>/rtcw/main/video/wolfintro.roq  the film at the start, as it is: the game runs without it

--parts film  makes only the film: for a card that has the files of version 0.1.0, which stay as they are

--only FILE  of the pak and the effects only the files that this list names, one a line (for tests); pictures and music are complete.
             'maps/crypt1*' is all that begins so.
--without DIR  a folder with rtcw/main: what its paks and sounds have is left out, and the new files are named --pak and --sounds
-j N         processes (default: all cores)
"""
import argparse, io, os, re, struct, sys, time, zipfile, zlib
from multiprocessing import Pool

try:
    import numpy as np
    from PIL import Image
except ImportError as e:
    sys.exit('convert.py needs %s: python3 -m pip install numpy pillow' % e.name)

GAMMA = 1.6         # r_gamma of the badge (main.c): the panel has no gamma table
LARGEST = 256       # pixels: no larger level is ever drawn
PACKED_LEVELS = 6   # softgl_int.h
CHUNK, MARK = 4064, 1016  # snd_local.h
PICTURES = ('.tga', '.jpg', '.jpeg')


def name_hash(name):
    """FNV-1a of the lower-case name without its extension, as Ready_Hash() in ef_card.c has it."""
    h = 2166136261
    dot = name.rfind('.')
    for c in (name[:dot] if dot > name.rfind('/') else name).encode('latin1'):
        h = ((h ^ c) * 16777619) & 0xffffffff
    return h


# --- the game's paks ---------------------------------------------------------------------------------------------------

def find_main(folder):
    """The folder with pak0.pk3, whatever its case, up to three levels down."""
    for root, dirs, files in os.walk(folder):
        if root[len(folder):].count(os.sep) >= 3: dirs[:] = []
        if 'pak0.pk3' in (f.lower() for f in files): return root
    sys.exit('There is no pak0.pk3 in %s: give the folder where the game is installed.' % folder)


class NameList(set):
    def __init__(self, lines):
        super().__init__(lines)
        self.begins = tuple(l[:-1] for l in self if l.endswith('*'))

    def has(self, name): return name in self or name.startswith(self.begins)


def read_list(file):
    with open(file) as f: return NameList(l.strip().lower().replace('\\', '/') for l in f if l.strip())


def there_already(folders):
    """The names in the paks and the hashes in the sounds of these cards."""
    names, hashes = set(), set()
    for d in folders:
        main = os.path.join(d, 'rtcw', 'main')
        for f in os.listdir(main):
            path = os.path.join(main, f)
            if f.endswith('.pk3'):
                with zipfile.ZipFile(path) as z: names.update(z.namelist())
            elif f.startswith('sounds'):
                with open(path, 'rb') as s:
                    n = struct.unpack('<4sI', s.read(8))[1]
                    hashes.update(h for h, _, _ in struct.iter_unpack('<IIi', s.read(12 * n)))
    return names, hashes


def read_paks(main):
    """{lower-case name with slashes: (pak, name in the pak)}: a later pak goes before an earlier one."""
    where = {}
    paks = sorted((f for f in os.listdir(main) if f.lower().endswith('.pk3') and not f.lower().startswith('mp_')), key=str.lower)
    for f in paks:
        with zipfile.ZipFile(os.path.join(main, f)) as z:
            for i in z.infolist():
                n = i.filename.replace('\\', '/').lower()
                if not n.endswith('/') and i.file_size: where[n] = (os.path.join(main, f), i.filename)
    lost = [p for p in ('sp_pak1.pk3', 'sp_pak2.pk3') if p not in (f.lower() for f in paks)]
    if lost: sys.exit('%s has no %s: is the single-player game installed?' % (main, ' and no '.join(lost)))
    print('%d files in %s' % (len(where), ', '.join(paks)))
    return where


open_paks = {}


def read(at):
    pak, name = at
    if pak not in open_paks: open_paks[pak] = zipfile.ZipFile(pak)
    return open_paks[pak].read(name)


# --- pictures ----------------------------------------------------------------------------------------------------------

def load_tga(d):
    idlen, cmap, kind = d[0], d[1], d[2]
    w, h, bits = struct.unpack_from('<HHB', d, 12)
    n, size, at = w * h, bits // 8, 18 + idlen
    if cmap or kind not in (2, 3, 10): raise ValueError('TGA of kind %d' % kind)
    if kind == 10:
        out, got = bytearray(), 0
        while got < n:
            k = d[at]; at += 1; c = (k & 127) + 1
            if k & 128: out += d[at:at + size] * c; at += size
            else: out += d[at:at + size * c]; at += size * c
            got += c
        raw = np.frombuffer(bytes(out[:n * size]), np.uint8)
    else:
        raw = np.frombuffer(d, np.uint8, n * size, at)
    raw = raw.reshape(h, w, size)[::-1]
    p = np.full((h, w, 4), 255, np.uint8)
    if size == 1: p[..., :3] = raw
    else: p[..., :3] = raw[..., 2::-1]
    if size == 4: p[..., 3] = raw[..., 3]
    return p


def load_picture(name, d):
    if name.endswith('.tga'): return load_tga(d)
    rgb = np.asarray(Image.open(io.BytesIO(d)).convert('RGB'))
    return np.dstack([rgb, np.full(rgb.shape[:2], 255, np.uint8)])


def resample(p, w, h):
    """ResampleTexture() of tr_image.c."""
    ih, iw = p.shape[:2]
    step = iw * 65536 // w
    x1 = ((step >> 2) + np.arange(w) * step) >> 16
    x2 = ((3 * (step >> 2)) + np.arange(w) * step) >> 16
    y1 = ((np.arange(h) + .25) * ih / h).astype(int)
    y2 = ((np.arange(h) + .75) * ih / h).astype(int)
    q = p.astype(np.uint16)
    return ((q[y1][:, x1] + q[y1][:, x2] + q[y2][:, x1] + q[y2][:, x2]) >> 2).astype(np.uint8)


def halve(p):
    """R_MipMap() with r_simpleMipMaps 1."""
    h, w = p.shape[:2]
    q = p.astype(np.uint16)
    if h == 1 and w == 1: return p
    if h == 1: return ((q[:, 0::2] + q[:, 1::2]) >> 1).astype(np.uint8)
    if w == 1: return ((q[0::2] + q[1::2]) >> 1).astype(np.uint8)
    return ((q[0::2, 0::2] + q[0::2, 1::2] + q[1::2, 0::2] + q[1::2, 1::2]) >> 2).astype(np.uint8)


def dull(p):
    """R_RMSE() < 1: half the size shows the same."""
    h, w = p.shape[:2]
    if w <= 32 or h <= 32: return False
    q = p[:h & ~1, :w & ~1].astype(np.int32)
    four = [q[0::2, 0::2], q[0::2, 1::2], q[1::2, 0::2], q[1::2, 1::2]]
    mean = sum(four) >> 2
    e = sum(abs(mean - f) for f in four).astype(np.float64)
    return np.sqrt((e * e).sum() / ((h >> 1) * (w >> 1) * 4)) < 1.0


WEIGHT = np.array([.55, 1., .4, 1.6], np.float32)
PART = np.array([1., 0., 2 / 3, 1 / 3], np.float32)


def to16(c, alpha):
    top = np.array([15, 15, 15, 15] if alpha else [31, 63, 31], np.float32)
    v = np.clip(np.floor(c * top / 255 + .5), 0, top).astype(np.int32)
    return v[:, 0] << 12 | v[:, 1] << 8 | v[:, 2] << 4 | v[:, 3] if alpha else v[:, 0] << 11 | v[:, 1] << 5 | v[:, 2]


def parts(t, alpha):
    return np.stack([t >> 12, t >> 8 & 15, t >> 4 & 15, t & 15] if alpha else [t >> 11, t >> 5 & 63, t & 31], -1)


def choose(px, a, b, alpha):
    """The error of each block with the colours a and b, and which of the four colours each texel takes."""
    scale = np.array([17] * 4 if alpha else [255 / 31, 255 / 63, 255 / 31], np.float32)
    pa, pb = parts(a, alpha), parts(b, alpha)
    c = np.stack([pa, pb, (2 * pa + pb + 1) // 3, (pa + 2 * pb + 1) // 3], 1) * scale  # block, colour, channel
    w = WEIGHT[:c.shape[2]]
    # |x - c|^2 = x.x - 2 x.c + c.c; x.x is the same for all four.
    e = (c * c * w).sum(2)[:, None, :] - 2 * np.matmul(px * w, c.transpose(0, 2, 1))
    at = e.argmin(2)
    return np.take_along_axis(e, at[..., None], 2)[..., 0].sum(1) + (px * px * w).sum((1, 2)), at


def pack4(p, alpha):
    """p4_pack() of components/softgl/pack4.c: blocks of 4x4 texels, two colours and two bits a texel."""
    h, w = p.shape[:2]
    n = 4 if alpha else 3
    px = p.reshape(h // 4, 4, w // 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4)
    if alpha: px = (px >> 4).astype(np.float32) * 17
    else: px = np.stack([(px[..., 0] >> 3) * np.float32(255 / 31), (px[..., 1] >> 2) * np.float32(255 / 63), (px[..., 2] >> 3) * np.float32(255 / 31)], -1)
    px = px.astype(np.float32)
    blocks, back = np.unique(px.reshape(len(px), -1), axis=0, return_inverse=True)
    out = np.concatenate([pack_blocks(blocks[i:i + 4096].reshape(-1, 16, n), alpha) for i in range(0, len(blocks), 4096)])
    return out[back.reshape(-1)].tobytes()


def pack_blocks(px, alpha):
    n, wt = px.shape[2], WEIGHT[:px.shape[2]]
    mean = px.mean(1)
    d = px - mean[:, None]
    cov = np.matmul((d * wt).transpose(0, 2, 1), d * wt)
    axis = np.ones((len(px), n), np.float32)
    for _ in range(12):
        v = np.matmul(cov, axis[..., None])[..., 0]
        m = abs(v).max(1, keepdims=True)
        axis = np.where(m < 1e-6, axis, v / np.maximum(m, 1e-6))
    along = np.matmul(d, axis[..., None])[..., 0] / (axis * axis).sum(1, keepdims=True)
    a = to16(mean + axis * along.min(1, keepdims=True), alpha)
    b = to16(mean + axis * along.max(1, keepdims=True), alpha)
    err, at = choose(px, a, b, alpha)

    def better(todo, a2, b2):
        e2, at2 = choose(px[todo], a2, b2, alpha)
        w = e2 < err[todo] - 1e-2
        k = todo[w]
        err[k], at[k], a[k], b[k] = e2[w], at2[w], a2[w], b2[w]
        return k

    todo = np.nonzero(err > 1e-2)[0]
    for _ in range(4):  # the two colours that fit the choice best, then the choice again
        if not len(todo): break
        q = PART[at[todo]]
        r = 1 - q
        aa, ab, bb = (q * q).sum(1), (q * r).sum(1), (r * r).sum(1)
        det = aa * bb - ab * ab
        ok = abs(det) >= 1e-4
        todo, q, r, aa, ab, bb, det = todo[ok], q[ok], r[ok], aa[ok, None], ab[ok, None], bb[ok, None], det[ok, None]
        ax, bx = np.matmul(q[:, None], px[todo])[:, 0], np.matmul(r[:, None], px[todo])[:, 0]
        todo = better(todo, to16((ax * bb - bx * ab) / det, alpha), to16((bx * aa - ax * ab) / det, alpha))
    masks = [15 << 12, 15 << 8, 15 << 4, 15] if alpha else [31 << 11, 63 << 5, 31]
    todo = np.nonzero(err > 16)[0]
    for mask in masks:  # one step up or down in one colour
        step = mask & -mask
        for which in (0, 1):
            for way in (-1, 1):
                t = (b if which else a)[todo]
                k = todo[(t & mask) != (0 if way < 0 else mask)]
                better(k, a[k] + (0 if which else way * step), b[k] + (way * step if which else 0))
    bits = (at.astype(np.uint32) << (2 * np.arange(16, dtype=np.uint32))).sum(1, dtype=np.uint32)
    return np.stack([a.astype(np.uint32) | b.astype(np.uint32) << 16, bits], 1).astype('<u4')


def convert_picture(job):
    """A picture as softgl.c keeps it: the levels from the largest that is drawn, those of more than 64 texels in 4 bits."""
    name, at, half = job
    try: p = load_picture(name, read(at))
    except Exception as e: return name, None, repr(e)
    h0, w0 = p.shape[:2]
    stem = os.path.splitext(name)[0]
    if stem == 'gfx/2d/bigchars': p = resample(p, 128, 256)  # drawn as 8x16 letters (rt_ui.c)
    if stem == 'ui/assets/wolfflamelogo': p = np.dstack([p[..., :3], np.minimum(255, p[..., :3].max(2).astype(np.uint16) * 2).astype(np.uint8)])  # on black, for over a picture
    while dull(p): p = resample(p, p.shape[1] >> 1, p.shape[0] >> 1)
    w, h = 1 << (p.shape[1].bit_length() - 1), 1 << (p.shape[0].bit_length() - 1)
    if (h, w) != p.shape[:2]: p = resample(p, w, h)
    alpha = bool((p[..., 3] != 255).any())
    table = np.array([min(255, int(255 * (i / 255) ** (1 / GAMMA) + .5)) for i in range(256)], np.uint8)
    drop = 0
    while max(p.shape[:2]) > LARGEST or (half and not drop): p = halve(p); drop += 1
    p[..., :3] = table[p[..., :3]]
    lh, lw = p.shape[0].bit_length() - 1, p.shape[1].bit_length() - 1
    pack = 0
    if 'font' not in name and lw + lh > 8 and lw > 2 and lh > 2:
        while pack < PACKED_LEVELS and lw + lh - 2 * pack > 6 and min(lw, lh) - pack > 1: pack += 1
    out = []
    for level in range(max(lw, lh) + 1):
        if level: p = halve(p)
        if level < pack:
            out.append(pack4(p, alpha))
            continue
        q = p.astype(np.uint16)
        t = (q[..., 0] >> 4) << 12 | (q[..., 1] >> 4) << 8 | (q[..., 2] >> 4) << 4 | q[..., 3] >> 4 if alpha else (q[..., 0] >> 3) << 11 | (q[..., 1] >> 2) << 5 | q[..., 2] >> 3
        out.append(t.astype('<u2').tobytes())
    return name, struct.pack('<HHBBBBBBH', w0, h0, 2 if alpha else 1, lw, lh, max(lw, lh) + 1, pack, drop, 0), b''.join(out)


def full_size(where):
    """The pictures that a shader asks for in their full size (nopicmip, nomipmaps)."""
    names = set()
    for n in where:
        if not (n.startswith('scripts/') and n.endswith('.shader')): continue
        text = re.sub(r'//[^\n]*|/\*.*?\*/', '', read(where[n]).decode('latin1').lower().replace('\\', '/'), flags=re.S)
        for body in re.findall(r'\{((?:[^{}]|\{[^{}]*\})*)\}', text):
            if 'nopicmip' not in body and 'nomipmaps' not in body: continue
            for line in re.findall(r'(?:map|clampmap|animmap|lightmap)\s+([^\n]*)', body):
                names |= {os.path.splitext(w)[0] for w in line.split()}
    return names


def write_index(path, magic, heads, bodies):
    """The magic word, the count, the heads sorted by hash, then the bodies, each from a multiple of 512 bytes."""
    order = sorted(heads)
    seen = {}
    for n in order:
        h = name_hash(n)
        if h in seen: sys.exit('Two names with one hash: %s, %s' % (n, seen[h]))
        seen[h] = n
    size = 8 + sum(8 + len(heads[n]) for n in order)
    at, where = (size + 511) & ~511, {}
    with open(path + '.part', 'wb') as f:
        f.seek(at)
        for n in order:
            where[n] = at
            f.write(bodies[n] + bytes(-len(bodies[n]) % 512))
            at += (len(bodies[n]) + 511) & ~511
        f.seek(0)
        f.write(magic + struct.pack('<I', len(order)))
        for n in sorted(order, key=name_hash): f.write(struct.pack('<II', name_hash(n), where[n]) + heads[n])
    os.replace(path + '.part', path)
    return at


def textures(where, out, pool):
    full = full_size(where)
    jobs = {}
    for n in sorted(where):
        stem, ext = os.path.splitext(n)
        if ext not in PICTURES or (stem in jobs and ext != '.tga'): continue
        half = n.startswith(('textures/', 'models/')) and stem not in full
        jobs[stem] = (n, where[n], half)
    heads, bodies = {}, {}
    for k, (name, head, body) in enumerate(pool.imap_unordered(convert_picture, sorted(jobs.values()), 4)):
        stem = os.path.splitext(name)[0]
        if head is None: print('  %s cannot be read: %s' % (name, body)); continue
        heads[stem + '.'], bodies[stem + '.'] = head, body  # name_hash() leaves out what follows the last dot
        progress('Textures', k + 1, len(jobs))
    return write_index(out, b'RTT1', heads, bodies), len(heads)


# --- sounds ------------------------------------------------------------------------------------------------------------

STEPS = np.array([7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
                  253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
                  3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767], np.int32)
MOVE = np.array([-1, -1, -1, -1, 2, 4, 6, 8] * 2, np.int32)
STRETCH = 16  # chunks that are coded in one go; the chunk before them sets the coder's state


def load_wav(d):
    """The samples as 22050 Hz mono, 16 bits."""
    if d[:4] != b'RIFF': raise ValueError('not a WAV file')
    at, fmt, pcm = 12, None, None
    while at + 8 <= len(d):
        kind, size = struct.unpack_from('<4sI', d, at)
        if kind == b'fmt ': fmt = struct.unpack_from('<HHIIHH', d, at + 8)
        if kind == b'data': pcm = d[at + 8:at + 8 + size]; break
        at += 8 + size + (size & 1)
    if not fmt or pcm is None or fmt[0] != 1: raise ValueError('WAV of kind %s' % (fmt and fmt[0]))
    ch, rate, bits = fmt[1], fmt[2], fmt[5]
    x = np.frombuffer(pcm[:len(pcm) // (ch * bits // 8) * (ch * bits // 8)], '<i2' if bits == 16 else np.uint8).astype(np.int32)
    if bits == 8: x = (x - 128) << 8
    x = x.reshape(-1, ch)
    if rate != 22050: x = x[(np.arange(int(len(x) * 22050 / rate)) * rate / 22050).astype(int)]
    return np.trunc(x.sum(1) / ch).astype(np.int16)


def encode(batch):
    """The IMA coder of snd_adpcm.c over many stretches at once. Each: (samples, samples before the first chunk)."""
    n = max(len(s) for s, _ in batch)
    x = np.zeros((n, len(batch)), np.int32)
    for i, (s, _) in enumerate(batch): x[:len(s), i] = s
    pred, index = x[0].copy(), np.zeros(len(batch), np.int32)
    codes = np.zeros((n, len(batch)), np.uint8)
    marks = np.zeros((n // MARK, len(batch), 2), np.int32)
    for t in range(n):
        if t % MARK == 0: marks[t // MARK, :, 0], marks[t // MARK, :, 1] = pred, index
        step = STEPS[index]
        diff = x[t] - pred
        sign = diff < 0
        diff = np.abs(diff)
        move = step >> 3
        b4 = diff >= step
        diff -= step * b4; move = move + step * b4; step >>= 1
        b2 = diff >= step
        diff -= step * b2; move += step * b2; step >>= 1
        b1 = diff >= step
        move += step * b1
        pred = np.clip(np.where(sign, pred - move, pred + move), -32768, 32767)
        code = b4 * 4 + b2 * 2 + b1 + sign * 8
        index = np.clip(index + MOVE[code], 0, 88)
        codes[t] = code
    out = []
    for i, (s, lead) in enumerate(batch):
        chunks = []
        for c in range(lead, len(s), CHUNK):
            m = marks[c // MARK:c // MARK + 4, i]
            k = codes[c:c + CHUNK, i]
            chunks.append(b''.join(struct.pack('<hbx', v, j) for v, j in m) + (k[0::2] << 4 | k[1::2]).astype(np.uint8).tobytes())
        out.append(b''.join(chunks))
    return out


def load_sound(job):
    name, at = job
    try: return name, load_wav(read(at))
    except Exception as e: return name, repr(e)


def sounds(where, out, pool, music, only=None, have=()):
    names = sorted(n for n in where if n.startswith('sound/') and n.endswith('.wav') and n.startswith('sound/music/') == music)
    if only: want = read_list(only); names = [n for n in names if want.has(n)]
    names = [n for n in names if name_hash(n) not in have]
    heads, stretches = {}, []  # (name, first sample, samples with those before the first chunk, how many those are)
    for name, x in pool.imap(load_sound, [(n, where[n]) for n in names], 8):
        if isinstance(x, str): print('  %s cannot be read: %s' % (name, x)); continue
        heads[name] = struct.pack('<i', len(x))
        x = np.concatenate([x, np.zeros(-len(x) % CHUNK, np.int16)])
        for c in range(0, len(x), STRETCH * CHUNK):
            lead = CHUNK if c else 0
            stretches.append((name, c, x[c - lead:c + STRETCH * CHUNK], lead))
    stretches.sort(key=lambda s: -len(s[2]))  # those of one length together
    batches = [stretches[i:i + 400] for i in range(0, len(stretches), 400)]
    coded, k = {}, 0
    for batch, result in zip(batches, pool.imap(encode, [[s[2:] for s in b] for b in batches])):
        for s, c in zip(batch, result): coded[s[:2]] = c
        k += len(batch); progress('Music' if music else 'Sounds', k, len(stretches))
    bodies = {n: [] for n in heads}
    for name, first in sorted(coded): bodies[name].append(coded[name, first])
    return write_index(out, b'RTS1', heads, {n: b''.join(b) for n, b in bodies.items()}), len(heads)


# --- the pak -----------------------------------------------------------------------------------------------------------

def map_sum(aas):
    """The sum of all bytes of the map, which the file with the soldiers' paths has: the badge need not read the map for it (cm_load.c)."""
    return bytes(b ^ (i * 119 & 255) for i, b in enumerate(aas[8:12]))


def pak(where, out, only, have=()):
    """All else without compression. The data of a file begins at a multiple of 512 bytes; that of a soldier's model so that its poses do."""
    skip = PICTURES + ('.wav', '.mp3', '.roq', '.dll', '.so', '.qvm')
    names = [n for n in sorted(where) if not n.endswith(skip)]
    if only:
        want = read_list(only)
        names = [n for n in names if want.has(n) or not n.startswith(('maps/', 'models/'))]
    names = [n for n in names if n not in have]
    sums = {n[:-4] + '.sum': n[:-4] + '_b0.aas' for n in names if n.endswith('.bsp') and n[:-4] + '_b0.aas' in where}
    names = sorted(names + list(sums))
    entries = []
    with open(out + '.part', 'wb') as f:
        for k, name in enumerate(names):
            data = map_sum(read(where[sums[name]])) if name in sums else read(where[name])
            n, crc, pos = name.encode('latin1'), zlib.crc32(data), f.tell()
            poses = struct.unpack_from('<i', data, 88)[0] if name.endswith('.mds') else 0
            pad = -(pos + 30 + len(n) + poses) % 512
            if 0 < pad < 4: pad += 512
            extra = struct.pack('<HH', 0x4152, pad - 4) + bytes(pad - 4) if pad else b''
            f.write(struct.pack('<4sHHHHHIIIHH', b'PK\3\4', 10, 0, 0, 0, 33, crc, len(data), len(data), len(n), len(extra)) + n + extra + data)
            entries.append(struct.pack('<4sHHHHHHIIIHHHHHII', b'PK\1\2', 10, 10, 0, 0, 0, 33, crc, len(data), len(data), len(n), 0, 0, 0, 0, 0, pos) + n)
            progress('Levels and models', k + 1, len(names))
        at, d = f.tell(), b''.join(entries)
        f.write(d + struct.pack('<4sHHHHIIH', b'PK\5\6', 0, 0, len(entries), len(entries), len(d), at, 0))
    os.replace(out + '.part', out)
    return os.path.getsize(out), len(names)


def film(where, out):
    """A plain copy. Its header says so if it is another kind of file."""
    data = read(where['video/wolfintro.roq']) if 'video/wolfintro.roq' in where else b''
    if data[:2] != b'\x84\x10':
        print('The film video/wolfintro.roq is not among the files of this game. The game runs without it.')
        return 0, 0
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out + '.part', 'wb') as f: f.write(data)
    os.replace(out + '.part', out)
    return len(data), 1


last = [0.0]


def progress(what, k, n):
    if not sys.stdout.isatty() or (k < n and time.time() - last[0] < .2): return
    last[0] = time.time()
    print('\r%s: %d of %d ' % (what, k, n), end='\n' if k == n else '', flush=True)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('game'), a.add_argument('card')
    a.add_argument('--only'), a.add_argument('--without', action='append', default=[]), a.add_argument('--pak', default='pak0.pk3'), a.add_argument('--sounds', default='sounds.bin')
    a.add_argument('-j', type=int, default=os.cpu_count())
    a.add_argument('--parts', default='textures,sounds,music,pak,film', help='which of the five to make')
    a = a.parse_args()
    where = read_paks(find_main(a.game))
    to = os.path.join(a.card, 'rtcw', 'main')
    os.makedirs(to, exist_ok=True)
    names, hashes = there_already(a.without)
    with Pool(a.j) as pool:
        for part, file, make in (('textures', 'textures.bin', lambda o: textures(where, o, pool)), ('sounds', a.sounds, lambda o: sounds(where, o, pool, False, a.only, hashes)),
                                 ('music', 'sounds1.bin', lambda o: sounds(where, o, pool, True)),
                                 ('pak', a.pak, lambda o: pak(where, o, a.only, names)), ('film', 'video/wolfintro.roq', lambda o: film(where, o))):
            if part not in a.parts.split(','): continue
            t = time.time()
            size, n = make(os.path.join(to, file))
            if not n: continue
            print('%s: %d files, %.1f MB, %.0f seconds' % (file, n, size / 1e6, time.time() - t))
    print('Copy the folder %s to the SD card.' % os.path.join(a.card, 'rtcw'))


if __name__ == '__main__':
    main()
