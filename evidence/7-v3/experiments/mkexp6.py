# #96 real meshes as a plain 3MF; each mesh is shifted so that its lowest point
# is at z = -shift, and the build item lifts it back by +shift.
import sys, re, zipfile
src = zipfile.ZipFile(sys.argv[1]).read("3D/3dmodel.model").decode()
bodies = dict(re.findall(r'<object id="(\d+)" type="model">(.*?)</object>', src, re.S))
def obj(i, name, body, shift):
    v = [tuple(map(float, x)) for x in re.findall(r'<vertex x="([^"]+)" y="([^"]+)" z="([^"]+)"', body)]
    t = re.findall(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"', body)
    zmin = min(p[2] for p in v)
    vs = "".join(f'<vertex x="{x:.5f}" y="{y:.5f}" z="{z - zmin - shift:.5f}"/>' for x, y, z in v)
    ts = "".join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in t)
    return f'<object id="{i}" name="{name}" type="model"><mesh><vertices>{vs}</vertices><triangles>{ts}</triangles></mesh></object>'
def write(path, s1, s2):
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"><resources>'
             + obj(1, "small-tree-1", bodies["2"], s1) + obj(2, "small-tree-base", bodies["3"], s2) + '</resources><build>'
             + f'<item objectid="1" transform="1 0 0 0 1 0 0 0 1 86 82.4 {s1}"/><item objectid="2" transform="1 0 0 0 1 0 0 0 1 181.906428 156.1 {s2}"/>'
             + '</build></model>\n')
    tpl = zipfile.ZipFile("t96-boxes.3mf")
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for n in ("[Content_Types].xml", "_rels/.rels"):
            z.writestr(n, tpl.read(n))
        z.writestr("3D/3dmodel.model", model)
for name, s1, s2 in (("rm-s0-0", 0, 0), ("rm-tree73", 73.1727219, 0), ("rm-base20", 0, 20), ("rm-both", 73.1727219, 20), ("rm-tree10", 10, 0), ("rm-base5", 0, 5)):
    write(name + ".3mf", s1, s2); print(name)
