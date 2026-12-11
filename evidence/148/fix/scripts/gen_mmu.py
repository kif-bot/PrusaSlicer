# gen_mmu.py I148_3MF OUTDIR: synthetic multi-material projects with the print config of the i148 project.
# One object: a 40 x 40 x 20 mm box (extruder 2) with parts of other extruders inside it.
#   mmu-funnel:  an upside-down cone (extruder 3) from z 4 to z 8, then a cylinder to the top: shallow sloped boundary.
#   mmu-sphere:  a 24 mm sphere (extruder 3) at the center: lower half widens, upper half narrows.
#   mmu-columns: two vertical cylinders (extruders 3, 4) from the bed to the top: vertical boundaries only,
#                expected byte-identical.
import math, sys, zipfile, re

def box(x0, y0, z0, x1, y1, z1):
    v = [(x, y, z) for z in (z0, z1) for y in (y0, y1) for x in (x0, x1)]
    t = [(0,2,1),(1,2,3),(4,5,6),(5,7,6),(0,1,4),(1,5,4),(2,6,3),(3,6,7),(0,4,2),(2,4,6),(1,3,5),(3,7,5)]
    return v, t

def frustum(cx, cy, z0, r0, z1, r1, n=96):
    v = [(cx + r0*math.cos(2*math.pi*i/n), cy + r0*math.sin(2*math.pi*i/n), z0) for i in range(n)]
    v += [(cx + r1*math.cos(2*math.pi*i/n), cy + r1*math.sin(2*math.pi*i/n), z1) for i in range(n)]
    v += [(cx, cy, z0), (cx, cy, z1)]
    b, t = 2*n, 2*n + 1; tri = []
    for i in range(n):
        j = (i + 1) % n
        tri += [(i, j, n + j), (i, n + j, n + i), (b, j, i), (t, n + i, n + j)]
    return v, tri

def sphere(cx, cy, cz, r, n=64, m=48):
    v = [(cx, cy, cz - r)]
    for k in range(1, m):
        th = math.pi * k / m - math.pi / 2
        v += [(cx + r*math.cos(th)*math.cos(2*math.pi*i/n), cy + r*math.cos(th)*math.sin(2*math.pi*i/n), cz + r*math.sin(th)) for i in range(n)]
    v.append((cx, cy, cz + r)); top = len(v) - 1; tri = []
    ring = lambda k, i: 1 + (k - 1)*n + i % n
    for i in range(n): tri.append((0, ring(1, i + 1), ring(1, i)))
    for k in range(1, m - 1):
        for i in range(n):
            a, b, c, d = ring(k, i), ring(k, i + 1), ring(k + 1, i), ring(k + 1, i + 1)
            tri += [(a, b, d), (a, d, c)]
    for i in range(n): tri.append((top, ring(m - 1, i), ring(m - 1, i + 1)))
    return v, tri

BOX = box(0, 0, 0, 40, 40, 20)
MODELS = {
    'mmu-funnel':  [('box', 2, BOX), ('funnel', 3, frustum(20, 20, 4, 3, 20, 3 + 16*1.5))],
    'mmu-sphere':  [('box', 2, BOX), ('ball', 3, sphere(20, 20, 10, 12))],
    'mmu-columns': [('box', 2, BOX), ('column-a', 3, frustum(12, 20, 0, 5, 20, 5)), ('column-b', 4, frustum(28, 20, 0, 5, 20, 5))],
}
# The funnel widens from 2 to 15 mm radius between z 4 and z 8 (0.65 mm a layer, more than one extrusion
# width, so the interface follows the slope), then goes straight up to the top.
MODELS['mmu-funnel'] = [('box', 2, BOX), ('funnel', 3, frustum(20, 20, 4, 2, 8, 15)), ('funnel-top', 3, frustum(20, 20, 8, 15, 20, 15))]

src = zipfile.ZipFile(sys.argv[1]); out = sys.argv[2]
config = src.read('Metadata/Slic3r_PE.config').decode()
config = re.sub(r'^; wipe_tower_x = .*$', '; wipe_tower_x = 10', config, flags=re.M)
config = re.sub(r'^; wipe_tower_y = .*$', '; wipe_tower_y = 140', config, flags=re.M)
for name, volumes in MODELS.items():
    verts, tris, cfg_vols = [], [], []
    for vname, ext, (v, t) in volumes:
        base = len(verts); first = len(tris)
        verts += v; tris += [(a + base, b + base, c + base) for a, b, c in t]
        cfg_vols.append(f'''  <volume firstid="{first}" lastid="{len(tris) - 1}">
   <metadata type="volume" key="name" value="{vname}"/>
   <metadata type="volume" key="volume_type" value="ModelPart"/>
   <metadata type="volume" key="matrix" value="1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1"/>
   <metadata type="volume" key="extruder" value="{ext}"/>
   <mesh edges_fixed="0" degenerate_facets="0" facets_removed="0" facets_reversed="0" backwards_edges="0"/>
  </volume>''')
    model = ['<?xml version="1.0" encoding="UTF-8"?>',
             '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" xmlns:slic3rpe="http://schemas.slic3r.org/3mf/2017/06">',
             ' <metadata name="slic3rpe:Version3mf">1</metadata>', ' <resources>', '  <object id="1" type="model">', '   <mesh>', '    <vertices>']
    model += [f'     <vertex x="{x:.6f}" y="{y:.6f}" z="{z:.6f}"/>' for x, y, z in verts]
    model += ['    </vertices>', '    <triangles>']
    model += [f'     <triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in tris]
    model += ['    </triangles>', '   </mesh>', '  </object>', ' </resources>', ' <build>',
              '  <item objectid="1" transform="1 0 0 0 1 0 0 0 1 120 60 0" printable="1"/>', ' </build>', '</model>']
    mcfg = ['<?xml version="1.0" encoding="UTF-8"?>', '<config>', ' <object id="1" instances_count="1">',
            f'  <metadata type="object" key="name" value="{name}"/>'] + cfg_vols + [' </object>', '</config>']
    with zipfile.ZipFile(f'{out}/{name}.3mf', 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('[Content_Types].xml', src.read('[Content_Types].xml'))
        z.writestr('_rels/.rels', '<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">\n <Relationship Target="/3D/3dmodel.model" Id="rel-1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>\n</Relationships>')
        z.writestr('3D/3dmodel.model', '\n'.join(model))
        z.writestr('Metadata/Slic3r_PE.config', config)
        z.writestr('Metadata/Slic3r_PE_model.config', '\n'.join(mcfg))
        z.writestr('Metadata/Prusa_Slicer_wipe_tower_information.xml', '<?xml version="1.0" encoding="utf-8"?>\n<wipe_tower_information bed_idx="0" position_x="10" position_y="140" rotation_deg="0"/>\n')
    print(name, len(verts), 'vertices', len(tris), 'triangles')
