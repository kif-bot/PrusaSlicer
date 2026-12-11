#!/usr/bin/env python3
"""Build the #166 corpus projects from the #167 project (a box with a modifier that sets perimeters=3)
and the #173 project. usage: mk166.py <dir with i167.3mf and i173.3mf> <out dir>"""
import re, sys, zipfile, os

MODIFIERS = {
    'g-walls': {'perimeter_speed': '17', 'external_perimeter_speed': '13'},
    'g-small': {'small_perimeter_speed': '11'},
    'g-gapfill': {'gap_fill_speed': '9'},
    'g-overhang': {'enable_dynamic_overhang_speeds': '1', 'overhang_speed_0': '3', 'bridge_speed': '7'},
    'g-infill': {'infill_speed': '23', 'solid_infill_speed': '19', 'top_solid_infill_speed': '14'},
    # Not a speed: the modifier still makes its own fill, the G-code must not change.
    'g-density': {'fill_density': '40%'},
}
LINE = b'   <metadata type="volume" key="perimeters" value="3"/>\n'

def rewrite(src, dst, member, change):
    with zipfile.ZipFile(src) as zi, zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED) as zo:
        for it in zi.infolist():
            data = zi.read(it.filename)
            if it.filename == member:
                data = change(data)
            zo.writestr(it, data)

src, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
for name, options in MODIFIERS.items():
    lines = b''.join(b'   <metadata type="volume" key="%s" value="%s"/>\n' % (k.encode(), v.encode()) for k, v in options.items())
    def change(data, lines=lines):
        assert data.count(LINE) == 1
        return data.replace(LINE, lines)
    rewrite(os.path.join(src, 'i167.3mf'), os.path.join(out, name + '.3mf'), 'Metadata/Slic3r_PE_model.config', change)
# #173 without its painted fuzzy skin: fuzzy skin is random, so the G-code differs from run to run.
rewrite(os.path.join(src, 'i173.3mf'), os.path.join(out, 'i173-nofuzzy.3mf'), '3D/3dmodel.model',
        lambda data: re.sub(rb' slic3rpe:fuzzy_skin="[^"]*"', b'', data))
