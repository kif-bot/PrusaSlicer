#!/usr/bin/env python3
"""Turn a 3.0 project of a painted box into one with a modifier on its +X side instead of the painting (#276).

Usage: python3 -B mkmod.py <in.3mf> <out.3mf> <extruder>

The painting is removed. A modifier, a box 8 mm wide on the +X side of the 40 mm box (x 32-40, full depth and
height), is added to the object with `extruder` set to <extruder>: a virtual extruder of the project (from mkve.py)
or a physical one.
"""
import json
import re
import sys
import zipfile

MODIFIER_MESH = """  <object id="10" >
   <mesh>
    <vertices>
     <vertex x="32" y="0" z="0"/>
     <vertex x="40" y="0" z="0"/>
     <vertex x="32" y="40" z="0"/>
     <vertex x="40" y="40" z="0"/>
     <vertex x="32" y="0" z="20"/>
     <vertex x="40" y="0" z="20"/>
     <vertex x="32" y="40" z="20"/>
     <vertex x="40" y="40" z="20"/>
    </vertices>
    <triangles>
     <triangle v1="0" v2="2" v3="1" />
     <triangle v1="1" v2="2" v3="3" />
     <triangle v1="4" v2="5" v3="6" />
     <triangle v1="5" v2="7" v3="6" />
     <triangle v1="0" v2="1" v3="4" />
     <triangle v1="1" v2="5" v3="4" />
     <triangle v1="2" v2="6" v3="3" />
     <triangle v1="3" v2="6" v3="7" />
     <triangle v1="0" v2="4" v3="2" />
     <triangle v1="2" v2="4" v3="6" />
     <triangle v1="1" v2="3" v3="5" />
     <triangle v1="3" v2="7" v3="5" />
    </triangles>
   </mesh>
  </object>
  <object id="11" name="modifier" >
   <components>
    <component objectid="10" />
   </components>
  </object>
"""


def main():
    src, dst, extruder = sys.argv[1], sys.argv[2], int(sys.argv[3])
    with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as zout:
        for item in zin.infolist():
            data = zin.read(item.filename)
            if item.filename == "3D/3dmodel.model":
                text = re.sub(r' slic3rpe:mmu_segmentation="[^"]*"', "", data.decode())
                marker = "  <!-- List of PrusaSlicer:ModelObject"
                assert text.count(marker) == 1
                text = text.replace(marker, MODIFIER_MESH + marker)
                old = '<component objectid="2" />\n   </components>\n  </object>\n </resources>'
                assert text.count(old) == 1
                text = text.replace(old, '<component objectid="2" />\n    <component objectid="11" />\n'
                                    '   </components>\n  </object>\n </resources>')
                data = text.encode()
            elif item.filename == "Metadata/PrusaSlicer3_project.json":
                d = json.loads(data)
                d["objects"][0]["volumes"].append(
                    {"id": 11, "type": "ParameterModifier", "volume_settings": {"extruder": extruder}})
                data = json.dumps(d, indent=1).encode()
            elif item.filename == "Metadata/Slic3r_facets_annotation.json":
                d = json.loads(data)
                for obj in d:
                    obj.pop("mmSegmentationFacets", None)
                    obj.pop("mmSegmentationFacetsVersion", None)
                data = json.dumps(d, indent=1).encode()
            zout.writestr(item, data)
    print(f"{dst}: modifier with extruder {extruder}")


if __name__ == "__main__":
    main()
