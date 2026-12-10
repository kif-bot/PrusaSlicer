#!/usr/bin/env python3
"""Compare fuzzy-skin jitter in G-code with the fuzzy-skin painting of a 2.x 3MF.
Painted facets (slic3rpe:fuzzy_skin, any leaf with state 1) are taken in world coordinates (item and volume
transform). For each layer, the painted facets crossing the layer plane give painted XY segments. Each jittery
perimeter segment (shorter than 0.35 mm, turning by more than 20 degrees; G2/G3 arcs are smooth and only move the position) is classed as near paint
(within --near mm of a painted segment of that layer) or far from paint.
usage: fuzzpaint.py file.3mf file.gcode [--near 1.0] [--png prefix --zs z1,z2]"""
import sys, re, zipfile, math, argparse, collections
import numpy as np
ap = argparse.ArgumentParser(); ap.add_argument('tmf'); ap.add_argument('gcode'); ap.add_argument('--near', type=float, default=1.0)
ap.add_argument('--png', default=''); ap.add_argument('--shift', type=float, default=0.); ap.add_argument('--zs', default='')
a = ap.parse_args()
def states(s):
    bits = []
    for ch in reversed(s):
        d = int(ch, 16); bits += [(d >> i) & 1 for i in range(4)]
    pos = [0]
    def nib():
        i = pos[0]; pos[0] += 4
        return bits[i] | bits[i+1] << 1 | bits[i+2] << 2 | bits[i+3] << 3
    out = set()
    def rec():
        code = nib(); n = code & 3
        if n:
            for _ in range(n + 1): rec()
        else: out.add((nib() + 3) if (code & 12) == 12 else code >> 2)
    rec(); return out
def mat(t):
    v = list(map(float, t.split())); M = np.eye(4); M[:3, :3] = np.array(v[:9]).reshape(3, 3).T; M[:3, 3] = v[9:12]; return M
z = zipfile.ZipFile(a.tmf); m = z.read('3D/3dmodel.model').decode(); cfg = z.read('Metadata/Slic3r_PE_model.config').decode()
items = {i: mat(t) for i, t in re.findall(r'<item objectid="(\d+)" transform="([^"]+)"', m)}
tris_all = []
for oid, body in re.findall(r'<object id="(\d+)" type="model">(.*?)</object>', m, re.S):
    V = np.array([[float(x), float(y), float(zz)] for x, y, zz in re.findall(r'<vertex x="([^"]+)" y="([^"]+)" z="([^"]+)"', body)])
    tris = re.findall(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"([^/]*)/>', body)
    ocfg = re.search(r'<object id="%s".*?</object>' % oid, cfg, re.S).group(0)
    I = items.get(oid, np.eye(4))
    for f, l, vb in re.findall(r'<volume firstid="(\d+)" lastid="(\d+)">(.*?)</volume>', ocfg, re.S):
        mm = re.search(r'key="matrix" value="([^"]+)"', vb)
        T = I @ (np.array(list(map(float, mm.group(1).split()))).reshape(4, 4) if mm else np.eye(4))
        for t in tris[int(f):int(l) + 1]:
            s = re.search(r'slic3rpe:fuzzy_skin="([0-9A-Fa-f]+)"', t[3])
            if s and 1 in states(s.group(1)):
                tris_all.append([(T @ np.append(V[int(k)], 1))[:3] for k in t[:3]])
SHIFT = a.shift
P = np.array(tris_all); P[:, :, 0] += SHIFT; print(f'painted fuzzy facets: {len(P)}')
def painted_segments(zc):
    out = []
    sel = P[(P[:, :, 2].min(1) <= zc) & (P[:, :, 2].max(1) >= zc)]
    for tri in sel:
        pts = []
        for i in range(3):
            p, q = tri[i], tri[(i + 1) % 3]
            if (p[2] - zc) * (q[2] - zc) <= 0 and p[2] != q[2]:
                t = (zc - p[2]) / (q[2] - p[2]); pts.append(p[:2] + t * (q[:2] - p[:2]))
        if len(pts) >= 2: out.append((pts[0], pts[1]))
    return out
def seg_dist(pt, segs):
    if not segs: return 1e9
    A = np.array([s[0] for s in segs]); B = np.array([s[1] for s in segs]); d = B - A
    t = np.clip(((pt - A) * d).sum(1) / np.maximum((d * d).sum(1), 1e-12), 0, 1)
    return np.sqrt((((A + t[:, None] * d) - pt) ** 2).sum(1)).min()
near = collections.Counter(); far = collections.Counter(); farz = collections.Counter(); jit = collections.defaultdict(list)
zc = None; role = None; x = y = None; pa = None; layer_h = 0.2; segs = []; lastz = 0
for line in open(a.gcode, errors='replace'):
    if line.startswith(';Z:'):
        zc = float(line[3:]); segs = painted_segments(zc - 0.5 * max(zc - lastz, 0.05)) ; lastz = zc; continue
    if line.startswith(';TYPE:'): role = line[6:].strip(); pa = None; continue
    c = line.split(';')[0].strip()
    if c.startswith(('G2 ', 'G3 ')):
        # An arc is smooth, not jitter: it only moves the position and ends the chain of turns.
        mt = dict((k, float(w)) for k, w in re.findall(r'([XY])([-\d.]+)', c)); x, y = mt.get('X', x), mt.get('Y', y); pa = None
        continue
    if not c.startswith(('G1 ', 'G0 ')): continue
    mt = dict((k, float(w)) for k, w in re.findall(r'([XYE])([-\d.]+)', c)); nx, ny = mt.get('X', x), mt.get('Y', y)
    if 'E' in mt and mt['E'] > 0 and x is not None and (nx, ny) != (x, y) and role in ('External perimeter', 'Perimeter', 'Overhang perimeter'):
        l = math.hypot(nx - x, ny - y); ang = math.atan2(ny - y, nx - x)
        if pa is not None and l < 0.35 and abs((ang - pa + math.pi) % (2 * math.pi) - math.pi) > math.radians(20):
            mid = np.array([(x + nx) / 2, (y + ny) / 2])
            if seg_dist(mid, segs) <= a.near: near[role] += l
            else: far[role] += l; farz[zc] += l; jit[zc].append(mid)
        pa = ang
    else: pa = None
    x, y = nx, ny
for r in sorted(set(near) | set(far)): print(f'{r:20s} jittery near paint {near[r]:8.0f} mm   far from paint {far[r]:8.0f} mm')
print('layers with most jitter far from paint:', [(z_, round(v)) for z_, v in farz.most_common(8)])
for z_, v in farz.most_common(3):
    pts = np.array(jit[z_]); print(f'  z {z_}: far jitter bbox {pts.min(0).round(1)} .. {pts.max(0).round(1)}')
