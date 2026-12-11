#!/usr/bin/env python3
"""Per G-code file: perimeter extrusion runs shorter than 0.5 mm (a run is a sequence of extrusion moves
without a travel or a retract in between: the separate seam gap stub), retracts, travel moves, travel or
wipe XY moves that start below the Z of the layer printed last, and the filament used.
G2/G3 arcs count as extrusion moves (their length is not needed here, the stubs are G1 moves)."""
import math, re, sys

def val(code, k):
    m = re.search(r'(?:^|\s)' + k + r'(-?[\d.]+)', code)
    return float(m.group(1)) if m else None

def analyse(path):
    x = y = z = 0.0
    layer_z = 0.0
    ext_layer_z = None
    role = ''
    run_len = 0.0
    run_role = ''
    in_run = False
    stubs = retracts = travels = low_xy = 0
    filament = ''
    def end_run():
        nonlocal in_run, stubs
        if in_run and 'erimeter' in run_role and run_len < 0.5:
            stubs += 1
        in_run = False
    for l in open(path):
        l = l.rstrip('\n')
        if l.startswith(';Z:'):
            layer_z = float(l[3:]); continue
        if l.startswith(';TYPE:'):
            end_run(); role = l[6:]; continue
        if l.startswith('; filament used [mm]'):
            filament = l.split('=')[1].strip(); continue
        code = l.split(';')[0]
        if not code.startswith(('G1', 'G2', 'G3')):
            continue
        nx, ny, nz, e = val(code, 'X'), val(code, 'Y'), val(code, 'Z'), val(code, 'E')
        xy = nx is not None or ny is not None
        tx = x if nx is None else nx
        ty = y if ny is None else ny
        if xy and e is not None and e >= 0:
            if not in_run:
                in_run = True; run_len = 0.0; run_role = role
            run_len += math.hypot(tx - x, ty - y)
            ext_layer_z = layer_z
        else:
            if e is not None and e < 0:
                end_run()
                if not xy:
                    retracts += 1
            if xy and e is None:
                end_run()
                travels += 1
            if xy and ext_layer_z is not None and z < ext_layer_z - 1e-6:
                low_xy += 1
        x, y = tx, ty
        if nz is not None:
            z = nz
    end_run()
    return stubs, retracts, travels, low_xy, filament

print('file stubs retracts travels low_xy filament_mm')
for p in sys.argv[1:]:
    print(p.split('/')[-1], *analyse(p))
