"""2.9.7 ini from the prusaslicer_config block of a 3.0 G-code: dedupe keys, support enforcers only, no layer_gcode
macros, ASCII G-code. usage: mkini297.py in.gcode out.ini"""
import sys
lines = open(sys.argv[1], errors='replace').read().splitlines()
i = lines.index('; prusaslicer_config = begin'); j = lines.index('; prusaslicer_config = end')
cfg = {}
for l in lines[i + 1:j]:
    if l.startswith('; ') and ' = ' in l:
        k, v = l[2:].split(' = ', 1)
        cfg.setdefault(k, v)
cfg['support_material'] = '1'; cfg['support_material_auto'] = '0'
cfg['layer_gcode'] = 'G92 E0'; cfg['binary_gcode'] = '0'
open(sys.argv[2], 'w').write(''.join(f'{k} = {v}\n' for k, v in cfg.items()))
print(len(cfg), 'keys')
