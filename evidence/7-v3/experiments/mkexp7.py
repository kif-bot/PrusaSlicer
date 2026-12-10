# Same files as mkexp5/mkexp6, with the PrusaSlicer 3MF version marker that
# 2.x project files carry ("slic3rpe:Version3mf"), and nothing else added.
import sys, zipfile
for name in sys.argv[1:]:
    src = zipfile.ZipFile(name + ".3mf")
    with zipfile.ZipFile(name + "-v.3mf", "w", zipfile.ZIP_DEFLATED) as z:
        for n in src.namelist():
            d = src.read(n)
            if n == "3D/3dmodel.model":
                d = d.decode().replace(
                    'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">',
                    'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" xmlns:slic3rpe="http://schemas.slic3r.org/3mf/2017/06"><metadata name="slic3rpe:Version3mf">1</metadata>', 1).encode()
                assert b"Version3mf" in d
            z.writestr(n, d)
    print(name + "-v")
