#!/usr/bin/env python3
"""Turn a 3.0 project of a box painted with extruder 2 into one painted with a virtual extruder (#276).

Usage: python3 -B mkve.py <in.3mf> <out.3mf> <virtual extruder id>

The project is the --export-3mf of the 3.0 command line (a printer, its profiles, the painted object). The virtual
extruder <id> (a 50/50 blend of tools 1 and 2) is added to the printer (`virtual_extruders` of the configuration
container, as the desktop application stores it), and every facet painted with extruder 2 is repainted with it.
"""
import json
import sys
import zipfile


def paint_code(state):
    """The TriangleSelector serialization of an unsplit triangle in `state`."""
    if state < 3:
        return "%X" % (state << 2)
    return "%X%X" % (state - 3, 0b1100)


def main():
    src, dst, vid = sys.argv[1], sys.argv[2], int(sys.argv[3])
    with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as zout:
        for item in zin.infolist():
            data = zin.read(item.filename)
            if item.filename == "Metadata/PrusaSlicer3_project.json":
                d = json.loads(data)
                d["config_containers"][0]["virtual_extruders"] = [
                    {"color": "#80FF80", "components": [{"extruder": 1, "ratio": 0.5}, {"extruder": 2, "ratio": 0.5}],
                     "id": vid, "kind": "fullspectrum"}]
                data = json.dumps(d, indent=1).encode()
            elif item.filename == "Metadata/Slic3r_facets_annotation.json":
                d = json.loads(data)
                n = 0
                for obj in d:
                    for f in obj.get("mmSegmentationFacets", []):
                        if f["dividing"] == paint_code(2):
                            f["dividing"] = paint_code(vid)
                            n += 1
                print(f"{dst}: {n} facets repainted with extruder {vid}")
                data = json.dumps(d, indent=1).encode()
            zout.writestr(item, data)


if __name__ == "__main__":
    main()
