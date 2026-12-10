import sys, re, zipfile
src = zipfile.ZipFile(sys.argv[1]).read("3D/3dmodel.model").decode()
bodies = dict(re.findall(r'<object id="(\d+)" type="model">(.*?)</object>', src, re.S))
def obj(i, name, body):
    v = [tuple(map(float, x)) for x in re.findall(r'<vertex x="([^"]+)" y="([^"]+)" z="([^"]+)"', body)]
    t = re.findall(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"', body)
    zmin = min(p[2] for p in v)
    vs = "".join(f'<vertex x="{x:.5f}" y="{y:.5f}" z="{z - zmin:.5f}"/>' for x, y, z in v)
    ts = "".join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in t)
    return f'<object id="{i}" name="{name}" type="model"><mesh><vertices>{vs}</vertices><triangles>{ts}</triangles></mesh></object>'
def write(path, items):
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"><resources>'
             + obj(1, "small-tree-1", bodies["2"]) + obj(2, "small-tree-base", bodies["3"]) + '</resources><build>'
             + "".join(f'<item objectid="{o}" transform="1 0 0 0 1 0 0 0 1 {x} {y} 0"/>' for o, x, y in items) + '</build></model>\n')
    tpl = zipfile.ZipFile("t96-boxes.3mf")
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for n in ("[Content_Types].xml", "_rels/.rels"):
            z.writestr(n, tpl.read(n))
        z.writestr("3D/3dmodel.model", model)
write("t96-realmeshes.3mf", [(1, 86, 82.4), (2, 181.906428, 156.1)])
print("t96-realmeshes c1")
