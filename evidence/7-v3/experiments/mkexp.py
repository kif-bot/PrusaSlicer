import re, zipfile, sys, math
sys.path.insert(0, sys.argv[2])
import gen_corpus as g
# (a) c1-tall-first with meshes centred in Z and a Z offset in the build item
lay = next(l for l in g.layouts() if l["name"] == "c1-tall-first")
def write_zoff(path, layout):
    objs, items = [], []
    for idx, o in enumerate(layout["objects"], start=1):
        v, t = g.mesh(o["shape"]); h = max(p[2] for p in v)
        v = [(x, y, z - h / 2) for x, y, z in v]
        vs = "".join(f'<vertex x="{x:.4f}" y="{y:.4f}" z="{z:.4f}"/>' for x, y, z in v)
        ts = "".join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in t)
        objs.append(f'<object id="{idx}" name="{o["name"]}" type="model"><mesh><vertices>{vs}</vertices><triangles>{ts}</triangles></mesh></object>')
        x, y, _ = o["instances"][0]
        items.append(f'<item objectid="{idx}" transform="1 0 0 0 1 0 0 0 1 {x} {y} {h/2}"/>')
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">'
             f'<resources>{"".join(objs)}</resources><build>{"".join(items)}</build></model>\n')
    src = zipfile.ZipFile(sys.argv[3])
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for n in ("[Content_Types].xml", "_rels/.rels"):
            z.writestr(n, src.read(n))
        z.writestr("3D/3dmodel.model", model)
write_zoff("c1-tall-first-zoff.3mf", lay)
# (b) the #96 project without small-tree-2 (object id 1), i.e. only its first bed
src = zipfile.ZipFile(sys.argv[1])
with zipfile.ZipFile("issue96-bed0.3mf", "w", zipfile.ZIP_DEFLATED) as z:
    for i in src.infolist():
        d = src.read(i.filename)
        if i.filename == "3D/3dmodel.model":
            s = d.decode()
            s = re.sub(r'<item objectid="1"[^>]*/>', "", s)
            s = re.sub(r'<object id="1" type="model">.*?</object>', "", s, flags=re.S)
            d = s.encode()
        if i.filename == "Metadata/Slic3r_PE_model.config":
            s = d.decode()
            s = re.sub(r'<object id="1" .*?</object>\n', "", s, flags=re.S)
            d = s.encode()
        z.writestr(i, d)
