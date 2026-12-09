#!/usr/bin/env python3
"""Writes each object of a 3MF as a binary STL named after the object (mesh in its own frame,
lifted so that it stands on Z=0)."""
import re, struct, sys, zipfile
src, outdir = sys.argv[1], sys.argv[2]
z = zipfile.ZipFile(src)
model = z.read('3D/3dmodel.model').decode('utf-8')
cfg = z.read('Metadata/Slic3r_PE_model.config').decode('utf-8')
names = dict(re.findall(r'<object id="(\d+)"[^>]*>\s*<metadata type="object" key="name" value="([^"]+)"', cfg))
for m in re.finditer(r'<object id="(\d+)" type="model">(.*?)</object>', model, re.S):
    oid, body = m.group(1), m.group(2)
    v = [tuple(map(float, t)) for t in re.findall(r'<vertex x="([^"]+)" y="([^"]+)" z="([^"]+)"', body)]
    t = [tuple(map(int, t)) for t in re.findall(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"', body)]
    zmin = min(p[2] for p in v)
    v = [(p[0], p[1], p[2] - zmin) for p in v]
    with open('%s/%s.stl' % (outdir, names[oid]), 'wb') as f:
        f.write(b'\0' * 80 + struct.pack('<I', len(t)))
        for a, b, c in t:
            f.write(struct.pack('<3f', 0, 0, 0) + struct.pack('<9f', *v[a], *v[b], *v[c]) + b'\0\0')
    print(names[oid], len(v), 'vertices', len(t), 'triangles')
