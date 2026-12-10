#!/usr/bin/env python3
"""Adds the public project file of upstream issue `prusa3d/PrusaSlicer#15101` (fork #96) to the
corpus: the 3MF as it is, one STL per object for the CLI arrange, and a layouts.json entry.

The file is not stored in the evidence (no licence is stated); fetch it with
  curl -L -o small-tree-2.zip https://github.com/user-attachments/files/24313042/small-tree-2.zip
  unzip small-tree-2.zip

Usage: add_issue96.py <small-tree-2.3mf> <corpus dir>
"""

import json
import re
import shutil
import struct
import sys
import zipfile
from pathlib import Path

NAME = "issue96-small-tree"


def main():
    src, corpus = Path(sys.argv[1]), Path(sys.argv[2])
    shutil.copyfile(src, corpus / f"{NAME}.3mf")
    with zipfile.ZipFile(src) as z:
        model = z.read("3D/3dmodel.model").decode()
        config = z.read("Metadata/Slic3r_PE_model.config").decode()
    names = dict(re.findall(r'<object id="(\d+)"[^>]*>\s*<metadata type="object" key="name" value="([^"]*)"', config))
    items = dict(re.findall(r'<item objectid="(\d+)" transform="([^"]*)"', model))
    out = corpus / NAME
    out.mkdir(exist_ok=True)
    order = []
    for oid, body in re.findall(r'<object id="(\d+)" type="model">(.*?)</object>', model, re.S):
        verts = [tuple(map(float, v)) for v in re.findall(r'<vertex x="([^"]+)" y="([^"]+)" z="([^"]+)"', body)]
        tris = [tuple(map(int, t)) for t in re.findall(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"', body)]
        m = list(map(float, items[oid].split()))
        def tr(p):
            x, y, z = p
            return (x * m[0] + y * m[3] + z * m[6] + m[9], x * m[1] + y * m[4] + z * m[7] + m[10],
                    x * m[2] + y * m[5] + z * m[8] + m[11])
        verts = [tr(v) for v in verts]
        data = bytearray(80) + struct.pack("<I", len(tris))
        for a, b, c in tris:
            data += struct.pack("<3f", 0, 0, 0)
            for p in (verts[a], verts[b], verts[c]):
                data += struct.pack("<3f", *p)
            data += b"\0\0"
        (out / f"{names[oid]}.stl").write_bytes(bytes(data))
        order.append(names[oid])
    layouts = json.loads((corpus / "layouts.json").read_text())
    layouts = [l for l in layouts if l["name"] != NAME]
    layouts.append({"name": NAME, "printer": "c1", "objects": [{"name": n} for n in order],
                    "note": "public project of upstream issue 15101 (fork #96): two trees and a base, "
                            "one tree on a second bed", "centre_mixed": False,
                    "stl_files": order, "duplicate": 1})
    (corpus / "layouts.json").write_text(json.dumps(layouts, indent=1) + "\n")
    print("objects:", order)


if __name__ == "__main__":
    main()
