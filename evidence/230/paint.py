#!/usr/bin/env python3
"""Coarse world-space footprint of painted support facets in a (2.x) 3MF.
usage: paint.py file.3mf [state=2]   (1 = enforcer, 2 = blocker)
Prints painted triangle count and world bbox and writes the painted triangles (world coordinates,
the item transform applied) to <file>.o<object>.s<state>.npy. Also applies the volume metadata transform;
on the three issue projects this gives the same coordinates as the item transform alone, on other
projects with a moved or scaled painted volume it may not. Triangles count as painted if any leaf has the state."""
import sys, re, zipfile
import numpy as np
def states(s):
    bits = []
    for ch in reversed(s):
        d = int(ch, 16)
        bits += [(d >> i) & 1 for i in range(4)]
    pos = [0]
    def nib():
        i = pos[0]; pos[0] += 4
        return bits[i] | bits[i+1] << 1 | bits[i+2] << 2 | bits[i+3] << 3
    out = set()
    def rec():
        code = nib(); n = code & 3
        if n:
            for _ in range(n + 1): rec()
        else:
            st = (nib() + 3) if (code & 12) == 12 else code >> 2
            out.add(st)
    rec(); return out
def mat(t):
    v = list(map(float, t.split()))
    M = np.eye(4); M[:3, :3] = np.array(v[:9]).reshape(3, 3).T; M[:3, 3] = v[9:12]; return M
z = zipfile.ZipFile(sys.argv[1]); want = int(sys.argv[2]) if len(sys.argv) > 2 else 2
m = z.read('3D/3dmodel.model').decode()
items = {i: mat(t) for i, t in re.findall(r'<item objectid="(\d+)" transform="([^"]+)"', m)}
cfg = z.read('Metadata/Slic3r_PE_model.config').decode()
for oid, body in re.findall(r'<object id="(\d+)" type="model">(.*?)</object>', m, re.S):
    V = np.array([[float(a), float(b), float(c)] for a, b, c in re.findall(r'<vertex x="([^"]+)" y="([^"]+)" z="([^"]+)"', body)])
    tris = re.findall(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"([^/]*)/>', body)
    ocfg = re.search(r'<object id="%s".*?</object>' % oid, cfg, re.S).group(0)
    vols = re.findall(r'<volume firstid="(\d+)" lastid="(\d+)">(.*?)</volume>', ocfg, re.S)
    I = items.get(oid, np.eye(4))
    pts = []
    for f, l, vb in vols:
        mm = re.search(r'key="matrix" value="([^"]+)"', vb)
        VM = np.array(list(map(float, mm.group(1).split()))).reshape(4, 4) if mm else np.eye(4)
        T = I @ VM
        for t in tris[int(f):int(l) + 1]:
            a = re.search(r'slic3rpe:custom_supports="([0-9A-Fa-f]+)"', t[3])
            if a and want in states(a.group(1)):
                for k in t[:3]:
                    p = T @ np.append(V[int(k)], 1); pts.append(p[:3])
    if pts:
        P = np.array(pts); print(f'object {oid}: painted tris {len(pts)//3}, world bbox min {P.min(0).round(1)} max {P.max(0).round(1)} det {np.linalg.det(I[:3,:3]):.2f}')
        np.save(sys.argv[1] + f'.o{oid}.s{want}.npy', P)
    else:
        print(f'object {oid}: no facets with state {want}')
