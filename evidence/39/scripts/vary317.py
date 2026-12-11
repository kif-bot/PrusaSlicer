#!/usr/bin/env python3
"""Local-only height variants of the #317 reporter project: shift every vertex above z=10 by delta
(walls are uniform between z=5 and z=22.88). Writes <out>/lidbox_rep_h<H>.3mf. Never publish outputs."""
import re, sys, zipfile
src, out = sys.argv[1], sys.argv[2]
zin = zipfile.ZipFile(src)
for H in (20, 25, 28, 29, 30, 31, 32, 35, 40, 50):
    d = H - 30.0
    def fix(mo):
        z = float(mo.group(2))
        return '%sz="%s"' % (mo.group(1), repr(z + d) if z > 10 else mo.group(2))
    with zipfile.ZipFile("%s/lidbox_rep_h%d.3mf" % (out, H), "w", zipfile.ZIP_DEFLATED) as zo:
        for info in zin.infolist():
            data = zin.read(info.filename)
            if info.filename == "3D/3dmodel.model":
                data = re.sub(r'(<vertex [^>]*?)z="([-\d.e]+)"', fix, data.decode()).encode()
            zo.writestr(info.filename, data)
