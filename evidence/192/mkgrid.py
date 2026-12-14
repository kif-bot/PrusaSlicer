#!/usr/bin/env python3
"""Writes a 3MF with a grid of tables (a 30 x 30 x 2 mm plate on a 4 x 4 x 12 mm post).
usage: mkgrid.py out.3mf n pitch objects|instances|cells|twoinst [xy-scale] [jitter-mm] (cells: each table with an 8 x 30 x 8 block under one side of its plate)"""
import sys, zipfile
out, n, pitch, mode = sys.argv[1], int(sys.argv[2]), float(sys.argv[3]), sys.argv[4]
k = float(sys.argv[5]) if len(sys.argv) > 5 else 1.
jit = float(sys.argv[6]) if len(sys.argv) > 6 else 0.
import random; random.seed(191)
def box(x0, y0, z0, dx, dy, dz, base):
    v = [(x0 + dx * (i & 1), y0 + dy * (i >> 1 & 1), z0 + dz * (i >> 2)) for i in range(8)]
    f = [(0,2,1),(1,2,3),(4,5,6),(5,7,6),(0,1,4),(1,5,4),(2,6,3),(3,6,7),(0,4,2),(2,4,6),(1,3,5),(3,7,5)]
    return v, [(a + base, b + base, c + base) for a, b, c in f]
v1, f1 = box(13 * k, 13 * k, 0, 4 * k, 4 * k, 12, 0); v2, f2 = box(0, 0, 12, 30 * k, 30 * k, 2, 8)
verts = ''.join(f'<vertex x="{x-15*k}" y="{y-15*k}" z="{z}"/>' for x, y, z in v1 + v2)
tris = ''.join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in f1 + f2)
mesh = f'<mesh><vertices>{verts}</vertices><triangles>{tris}</triangles></mesh>'
cx, cy = 125 - (n - 1) * pitch / 2, 105 - (n - 1) * pitch / 2
pos = [(cx + i * pitch + random.uniform(-jit, jit), cy + j * pitch + random.uniform(-jit, jit)) for j in range(n) for i in range(n)]
bv, bf = box(-4, -15, 0, 8, 30, 8, 0)
bmesh = ('<mesh><vertices>' + ''.join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for x, y, z in bv) + '</vertices><triangles>'
         + ''.join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in bf) + '</triangles></mesh>')
if mode == 'twoinst':
    # One table with two instances pitch apart in Y, a block under the plate of the first instance only.
    x, y = 125., 105. - pitch / 2
    res = f'<object id="1" type="model">{mesh}</object><object id="2" type="model">{bmesh}</object>'
    items = (f'<item objectid="1" transform="1 0 0 0 1 0 0 0 1 {x} {y} 0"/><item objectid="1" transform="1 0 0 0 1 0 0 0 1 {x} {y + pitch} 0"/>'
             f'<item objectid="2" transform="1 0 0 0 1 0 0 0 1 {x + 9} {y} 0"/>')
elif mode == 'cells':
    res = ''.join(f'<object id="{2*k+1}" type="model">{mesh}</object><object id="{2*k+2}" type="model">{bmesh}</object>' for k in range(len(pos)))
    items = ''.join(f'<item objectid="{2*k+1}" transform="1 0 0 0 1 0 0 0 1 {x} {y} 0"/><item objectid="{2*k+2}" transform="1 0 0 0 1 0 0 0 1 {x+9} {y} 0"/>' for k, (x, y) in enumerate(pos))
else:
    nobj = len(pos) if mode == 'objects' else 1
    res = ''.join(f'<object id="{k+1}" type="model">{mesh}</object>' for k in range(nobj))
    items = ''.join(f'<item objectid="{(k+1) if mode == "objects" else 1}" transform="1 0 0 0 1 0 0 0 1 {x} {y} 0"/>' for k, (x, y) in enumerate(pos))
model = ('<?xml version="1.0" encoding="UTF-8"?><model unit="millimeter" xml:lang="en-US" '
         'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">'
         f'<resources>{res}</resources><build>{items}</build></model>')
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    z.writestr('[Content_Types].xml', '<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
    z.writestr('_rels/.rels', '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel0" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
    z.writestr('3D/3dmodel.model', model)
