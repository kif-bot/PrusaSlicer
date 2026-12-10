#!/usr/bin/env python3
"""From the #167 project (one box with a modifier), make #170 test projects:
 vlh+range: a variable layer height profile of 0.1 mm over the whole object plus a height range 5-10 mm with layer_height 0.3
 range:     the height range only (control)
 vlh:       the profile only (control)
usage: mk170.py in.3mf outdir"""
import sys, zipfile
src, out = sys.argv[1:]
RANGE = '<?xml version="1.0" encoding="utf-8"?>\n<objects>\n <object id="1">\n  <range min_z="5" max_z="10">\n   <option opt_key="extruder">0</option>\n   <option opt_key="layer_height">0.3</option>\n  </range>\n </object>\n</objects>\n'
def profile(top):
    pts = []; z = 0.0
    while z <= top + 1e-9: pts += [f'{z:.6f}', '0.100000']; z += 0.1
    return 'object_id=1|' + ';'.join(pts) + '\n'
for name, vlh, rng in (('i170-vlh-range', True, True), ('i170-range', False, True), ('i170-vlh', True, False)):
    zi = zipfile.ZipFile(src); zo = zipfile.ZipFile(f'{out}/{name}.3mf', 'w', zipfile.ZIP_DEFLATED)
    for it in zi.infolist(): zo.writestr(it, zi.read(it.filename))
    if vlh: zo.writestr('Metadata/Slic3r_PE_layer_heights_profile.txt', profile(30.0))
    if rng: zo.writestr('Metadata/Prusa_Slicer_layer_config_ranges.xml', RANGE)
    zo.close()
