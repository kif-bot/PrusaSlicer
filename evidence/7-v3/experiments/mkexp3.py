import sys, re, zipfile
sys.path.insert(0, sys.argv[1])
import gen_corpus as g
box, cyl, at = g.box, g.cyl, g.at
lays = {
 "t96-boxes": ("c1", [box("tree", 104.8, 105.4, 146.3, at(86, 82.4)), box("base", 67.8, 68, 40, at(181.9, 156.1))]),
 "t96-cyl":   ("c1", [cyl("tree", 52.5, 146.3, at(86, 82.4)), box("base", 67.8, 68, 40, at(181.9, 156.1))]),
}
for name, (pr, objs) in lays.items():
    g.write_3mf(f"{name}.3mf", {"name": name, "printer": pr, "objects": objs, "centre_mixed": False})
    print(name, pr)
# the real tree mesh with a box base (base-at-zero meshes, positions as in the project)
src = zipfile.ZipFile(sys.argv[2]).read("3D/3dmodel.model").decode()
body = dict(re.findall(r'<object id="(\d+)" type="model">(.*?)</object>', src, re.S))["2"]
v = [tuple(map(float, x)) for x in re.findall(r'<vertex x="([^"]+)" y="([^"]+)" z="([^"]+)"', body)]
t = [tuple(map(int, x)) for x in re.findall(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"', body)]
zmin = min(p[2] for p in v)
v = [(x, y, z - zmin) for x, y, z in v]
bv, bt = g.mesh(["box", 67.8, 68, 40])
def obj(i, name, v, t):
    vs = "".join(f'<vertex x="{x:.4f}" y="{y:.4f}" z="{z:.4f}"/>' for x, y, z in v)
    ts = "".join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in t)
    return f'<object id="{i}" name="{name}" type="model"><mesh><vertices>{vs}</vertices><triangles>{ts}</triangles></mesh></object>'
model = ('<?xml version="1.0" encoding="UTF-8"?>\n<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"><resources>'
         + obj(1, "tree", v, t) + obj(2, "base", bv, bt) + '</resources><build><item objectid="1" transform="1 0 0 0 1 0 0 0 1 86 82.4 0"/>'
         '<item objectid="2" transform="1 0 0 0 1 0 0 0 1 181.9 156.1 0"/></build></model>\n')
tpl = zipfile.ZipFile("t96-boxes.3mf")
with zipfile.ZipFile("t96-treemesh.3mf", "w", zipfile.ZIP_DEFLATED) as z:
    for n in ("[Content_Types].xml", "_rels/.rels"):
        z.writestr(n, tpl.read(n))
    z.writestr("3D/3dmodel.model", model)
print("t96-treemesh c1")
