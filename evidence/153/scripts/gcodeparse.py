"""Minimal PrusaSlicer G-code parser: layers by ;Z:, roles by ;TYPE:, G1/G2/G3 (I/J) split into chords.
Returns list of layers: dict(z, segs=[(role, tool, width, x0,y0,x1,y1, extruding)])"""
import math, re
def parse(path, arc_seg=0.2):
    layers = []; cur = None
    x = y = 0.0; e_rel = False; role = None; width = None; tool = 0; e_abs = 0.0; height = None
    def newlayer(z):
        nonlocal cur
        cur = dict(z=z, segs=[], h=0.0); layers.append(cur)
    newlayer(0.0)
    for line in open(path, errors='replace'):
        if line.startswith(';'):
            if line.startswith(';Z:'): newlayer(float(line[3:]))
            elif line.startswith(';TYPE:'): role = line[6:].strip()
            elif line.startswith(';WIDTH:'): width = float(line[7:])
            elif line.startswith(';HEIGHT:'): height = float(line[8:])
            continue
        c = line.split(';', 1)[0].strip()
        if not c: continue
        w = c.split()
        g = w[0]
        if g == 'M83': e_rel = True; continue
        if g == 'M82': e_rel = False; continue
        if g[0] == 'T' and g[1:].isdigit(): tool = int(g[1:]); continue
        if g == 'G92':
            for t in w[1:]:
                if t.startswith('E'): e_abs = float(t[1:])
            continue
        if g not in ('G0', 'G1', 'G2', 'G3'): continue
        p = {t[0]: float(t[1:]) for t in w[1:] if len(t) > 1 and t[0] in 'XYZEIJF'}
        nx, ny = p.get('X', x), p.get('Y', y)
        if e_rel: ext = p.get('E', 0.0) > 0
        elif 'E' in p: ext = p['E'] > e_abs + 1e-6; e_abs = p['E']
        else: ext = False
        if g == 'G92' : pass
        if ext and height and role not in ('Support material', 'Support material interface'): cur['h'] = max(cur['h'], height)
        if g in ('G0', 'G1'):
            if nx != x or ny != y:
                cur['segs'].append((role, tool, width, x, y, nx, ny, ext))
        else:
            cx, cy = x + p.get('I', 0), y + p.get('J', 0)
            r = math.hypot(x - cx, y - cy)
            a0 = math.atan2(y - cy, x - cx); a1 = math.atan2(ny - cy, nx - cx)
            if g == 'G2':
                if a1 >= a0: a1 -= 2 * math.pi
            else:
                if a1 <= a0: a1 += 2 * math.pi
            n = max(1, int(abs(a1 - a0) * r / arc_seg))
            px, py = x, y
            for i in range(1, n + 1):
                a = a0 + (a1 - a0) * i / n
                qx, qy = (cx + r * math.cos(a), cy + r * math.sin(a)) if i < n else (nx, ny)
                cur['segs'].append((role, tool, width, px, py, qx, qy, ext)); px, py = qx, qy
        x, y = nx, ny
    return layers
def layer_at(layers, z):
    return [l for l in layers if abs(l['z'] - z) < 1e-4]
