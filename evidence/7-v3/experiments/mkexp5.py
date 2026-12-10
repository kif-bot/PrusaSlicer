# Minimal #96 reproduction: two boxes, same positions as the #96 bed, with the
# mesh stored centred in Z and lifted by the build item transform (as 2.x project
# files store it) for the tall box, the short box, both, or neither.
import zipfile
def box(i, name, sx, sy, sz, zc):
    z0, z1 = (-sz / 2, sz / 2) if zc else (0, sz)
    v = [(x, y, z) for z in (z0, z1) for y in (-sy / 2, sy / 2) for x in (-sx / 2, sx / 2)]
    t = [(0,2,1),(1,2,3),(4,5,6),(5,7,6),(0,1,4),(1,5,4),(2,6,3),(3,6,7),(0,4,2),(2,4,6),(1,3,5),(3,7,5)]
    vs = "".join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for x, y, z in v)
    ts = "".join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in t)
    return f'<object id="{i}" name="{name}" type="model"><mesh><vertices>{vs}</vertices><triangles>{ts}</triangles></mesh></object>'
CT = '<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>'
RELS = '<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel-1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>'
def write(path, tall_zc, short_zc):
    objs = box(1, "tall", 104.7, 105.4, 146.3, tall_zc) + box(2, "short", 67.9, 67.9, 40, short_zc)
    items = (f'<item objectid="1" transform="1 0 0 0 1 0 0 0 1 86 82.4 {73.15 if tall_zc else 0}"/>'
             f'<item objectid="2" transform="1 0 0 0 1 0 0 0 1 181.9 156.1 {20 if short_zc else 0}"/>')
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"><resources>'
             + objs + '</resources><build>' + items + '</build></model>\n')
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", CT); z.writestr("_rels/.rels", RELS); z.writestr("3D/3dmodel.model", model)
for name, a, b in (("zc-none", 0, 0), ("zc-tall", 1, 0), ("zc-short", 0, 1), ("zc-both", 1, 1)):
    write(name + ".3mf", a, b); print(name, "c1")
