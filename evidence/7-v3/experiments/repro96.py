# Minimal reproduction of the #96 verdict divergence: the bed-0 objects of the
# public #96 project (small-tree-2.zip, upstream prusa3d/PrusaSlicer#15101), as a
# plain 3MF with only the model file (no 2.x project config, no model config).
# Usage: python3 repro96.py small-tree-2.3mf repro96.3mf
import re, sys, zipfile
src = zipfile.ZipFile(sys.argv[1])
model = src.read("3D/3dmodel.model").decode()
model = re.sub(r'<item objectid="1"[^>]*/>', "", model)                            # drop small-tree-2 (bed 1)
model = re.sub(r'<object id="1" type="model">.*?</object>', "", model, flags=re.S)
with zipfile.ZipFile(sys.argv[2], "w", zipfile.ZIP_DEFLATED) as z:
    for n in ("[Content_Types].xml", "_rels/.rels"):
        z.writestr(n, src.read(n))
    z.writestr("3D/3dmodel.model", model)
