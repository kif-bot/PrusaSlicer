"""usage: mk3mf.py out.3mf [single]: objects 'box' (3 build items, the 2nd rotated 90 deg about X), 'cube10', 'cube15'; with "single" one build item per object."""
import zipfile, sys
def box(sx, sy, sz):
    v = [(x, y, z) for z in (0, sz) for y in (0, sy) for x in (0, sx)]
    v = [(x - sx / 2, y - sy / 2, z - sz / 2) for x, y, z in v]
    f = [(0,2,1),(1,2,3),(4,5,6),(5,7,6),(0,1,4),(1,5,4),(2,6,3),(3,6,7),(0,4,2),(2,4,6),(1,3,5),(3,7,5)]
    vs = ''.join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for x, y, z in v)
    ts = ''.join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in f)
    return f'<mesh><vertices>{vs}</vertices><triangles>{ts}</triangles></mesh>'
objs = [(1, 'box', box(20, 10, 6)), (2, 'cube10', box(10, 10, 10)), (3, 'cube15', box(15, 15, 15))]
ident = lambda x, y, z: f'1 0 0 0 1 0 0 0 1 {x} {y} {z}'
rotx = lambda x, y, z: f'1 0 0 0 0 1 0 -1 0 {x} {y} {z}'
items = [(1, ident(60, 60, 3)), (1, rotx(60, 100, 5)), (1, ident(60, 140, 3)), (2, ident(110, 60, 5)), (3, ident(110, 110, 7.5))]
if len(sys.argv) > 2: items = [(1, ident(60, 60, 3)), (2, ident(110, 60, 5)), (3, ident(110, 110, 7.5))]
model = ('<?xml version="1.0" encoding="UTF-8"?><model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"><resources>'
    + ''.join(f'<object id="{i}" name="{n}" type="model">{m}</object>' for i, n, m in objs)
    + '</resources><build>' + ''.join(f'<item objectid="{i}" transform="{t}"/>' for i, t in items) + '</build></model>')
with zipfile.ZipFile(sys.argv[1], 'w') as z:
    z.writestr('[Content_Types].xml', '<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
    z.writestr('_rels/.rels', '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel0" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
    z.writestr('3D/3dmodel.model', model)
