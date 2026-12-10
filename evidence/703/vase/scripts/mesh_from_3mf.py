# Writes the meshes of the objects of a 3MF (with the build transformations) as one binary STL.
import struct, sys, zipfile
import xml.etree.ElementTree as ET
NS = {"m": "http://schemas.microsoft.com/3dmanufacturing/core/2015/02"}
root = ET.fromstring(zipfile.ZipFile(sys.argv[1]).read("3D/3dmodel.model"))
objects = {o.get("id"): o for o in root.find("m:resources", NS).findall("m:object", NS)}
triangles = []
for item in root.find("m:build", NS).findall("m:item", NS):
    t = [float(v) for v in (item.get("transform") or "1 0 0 0 1 0 0 0 1 0 0 0").split()]
    mesh = objects[item.get("objectid")].find("m:mesh", NS)
    vs = []
    for v in mesh.find("m:vertices", NS):
        x, y, z = (float(v.get(a)) for a in "xyz")
        vs.append((x*t[0] + y*t[3] + z*t[6] + t[9], x*t[1] + y*t[4] + z*t[7] + t[10], x*t[2] + y*t[5] + z*t[8] + t[11]))
    for tri in mesh.find("m:triangles", NS):
        triangles.append([vs[int(tri.get(k))] for k in ("v1", "v2", "v3")])
with open(sys.argv[2], "wb") as f:
    f.write(b"\0" * 80 + struct.pack("<I", len(triangles)))
    for tri in triangles:
        f.write(struct.pack("<3f", 0, 0, 0))
        for v in tri:
            f.write(struct.pack("<3f", *v))
        f.write(b"\0\0")
print("%d triangles" % len(triangles))
