# Variants of b-nocfg (the #96 bed-0 model file alone): one textual change each.
import sys, zipfile
src = zipfile.ZipFile(sys.argv[1]); m = src.read("3D/3dmodel.model").decode()
V = {
  "bn-names": m.replace('<object id="2" type="model">', '<object id="2" name="small-tree-1" type="model">').replace('<object id="3" type="model">', '<object id="3" name="small-tree-base" type="model">'),
  "bn-ids": m.replace('<object id="2"', '<object id="1"').replace('<object id="3"', '<object id="2"').replace('objectid="2"', 'objectid="1"').replace('objectid="3"', 'objectid="2"'),
  "bn-noprintable": m.replace(' printable="1"', ''),
  "bn-nometa": "\n".join(l for l in m.split("\n") if not l.lstrip().startswith("<metadata")),
}
for name, d in V.items():
    assert d != m, name
    with zipfile.ZipFile(name + ".3mf", "w", zipfile.ZIP_DEFLATED) as z:
        for n in src.namelist(): z.writestr(n, d if n == "3D/3dmodel.model" else src.read(n))
    print(name)
