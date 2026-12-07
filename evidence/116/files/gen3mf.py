# Writes 3MF files with geometry only (no configuration), like the files of the reports.
import sys, zipfile
def box(mn, size):
    x0, y0, z0 = mn; x1, y1, z1 = x0 + size[0], y0 + size[1], z0 + size[2]
    v = [(x0,y0,z0),(x1,y0,z0),(x1,y1,z0),(x0,y1,z0),(x0,y0,z1),(x1,y0,z1),(x1,y1,z1),(x0,y1,z1)]
    t = [(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
    return v, t
def write(path, boxes):
    objs = []
    for i, (mn, size) in enumerate(boxes, 1):
        v, t = box(mn, size)
        vs = ''.join('<vertex x="%g" y="%g" z="%g"/>' % p for p in v)
        ts = ''.join('<triangle v1="%d" v2="%d" v3="%d"/>' % p for p in t)
        objs.append('<object id="%d" name="Part %d" type="model"><mesh><vertices>%s</vertices><triangles>%s</triangles></mesh></object>' % (i, i, vs, ts))
    items = ''.join('<item objectid="%d"/>' % i for i in range(1, len(boxes) + 1))
    model = ('<?xml version="1.0" encoding="UTF-8"?><model unit="millimeter" xml:lang="en-US" '
             'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"><resources>%s</resources>'
             '<build>%s</build></model>') % (''.join(objs), items)
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('[Content_Types].xml', '<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
        z.writestr('_rels/.rels', '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel0" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
        z.writestr('3D/3dmodel.model', model)
out = sys.argv[1]
# 116/117: a part far from the origin and above the plate.
write(out + '/far.3mf', [((183, -140, 262), (30, 40, 35))])
# 117: parts stacked at multiple heights.
write(out + '/stacked.3mf', [((0, 0, 0), (40, 40, 25)), ((5, 5, 25), (30, 30, 25)), ((10, 10, 50), (20, 20, 25))])
