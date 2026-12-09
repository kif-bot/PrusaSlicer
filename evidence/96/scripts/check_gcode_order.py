#!/usr/bin/env python3
"""Checks the print order of a sequential (complete_objects) G-code against a gantry model.

Usage: check_gcode_order.py GCODE GEOMETRIES_JSON PRINTER_MODEL

1. Splits the G-code into objects at each Z restart (an extrusion at the first layer height after
   higher layers) and names each part by the object label active there (M486 / '; printing object').
2. V4: for every object printed after another one, and every slice of the extruder and gantry
   model above the nozzle (the convex slices of the print head and the box slices of the gantry,
   each at its height), no extrusion point of a finished object above the height of the slice may
   be hit while the later object is printed. Prints one line per violation, exits 1 when there is one.

The slice polygons of the gantry data are stored as the solver of libseqarrange uses them: the
zone of nozzle positions, relative to a point of an object, in which that point is hit. So a point Q
of a finished object is hit by a slice P when the nozzle N is in Q + P. A box slice is swept along
the bed, so its polygon is replaced by its bounding rectangle, as the solver does. The slice at
height 0 is the nozzle itself and is not checked (it is the object footprint spacing).
Extrusions include skirts and brims (the solver does not model them), not the purge line.
"""
import json
import re
import sys


def parse_polygon(text):
    pts = []
    for pair in text.split(';'):
        pair = pair.strip()
        if pair:
            x, y = pair.split(',')
            pts.append((float(x), float(y)))
    return pts


def slices_of(geometries, model):
    data = json.load(open(geometries, encoding='utf-8'))
    for printer in data['printers']:
        if model in printer.get('printer_models', []):
            out = []
            for s in printer['slices']:
                height = float(s['height'])
                if height <= 0.:
                    continue
                polygons = [parse_polygon(p) for p in s['polygons']]
                if s['type'] == 'box':
                    rects = []
                    for pts in polygons:
                        xs = [q[0] for q in pts]
                        ys = [q[1] for q in pts]
                        rects.append([(min(xs), min(ys)), (max(xs), min(ys)), (max(xs), max(ys)), (min(xs), max(ys))])
                    polygons = rects
                out.append((height, s['type'], polygons))
            return out
    raise SystemExit('printer model %s not in the geometries' % model)


def inside(poly, x, y):
    # Even-odd rule, boundary counts as inside within a small tolerance.
    c = False
    n = len(poly)
    for i in range(n):
        x1, y1 = poly[i]
        x2, y2 = poly[(i + 1) % n]
        if (y1 > y) != (y2 > y):
            xi = x1 + (y - y1) * (x2 - x1) / (y2 - y1)
            if x < xi:
                c = not c
    return c


names = {}


def distance_outside(poly, x, y):
    # Distance of (x, y) to the polygon, negative inside.
    best = float('inf')
    n = len(poly)
    for i in range(n):
        x1, y1 = poly[i]
        x2, y2 = poly[(i + 1) % n]
        dx, dy = x2 - x1, y2 - y1
        t = max(0., min(1., ((x - x1) * dx + (y - y1) * dy) / (dx * dx + dy * dy)))
        px, py = x1 + t * dx, y1 + t * dy
        best = min(best, ((x - px) ** 2 + (y - py) ** 2) ** 0.5)
    return -best if inside(poly, x, y) else best


def margin(done, later, height, polygons):
    above = [(px, py) for (px, py, pz) in done['points'] if pz > height]
    above = above[::max(1, len(above) // 400)]
    nozzle = later['points'][::max(1, len(later['points']) // 400)]
    best = float('inf')
    for poly in polygons:
        for (qx, qy) in above:
            for (nx, ny, _) in nozzle:
                best = min(best, distance_outside(poly, nx - qx, ny - qy))
    return best


def read_objects(path):
    objects = []
    label = None
    x = y = z = 0.
    e_abs = False
    last_e = 0.
    first_layer_z = None
    cur = None
    kind = ''
    num = re.compile(r'([XYZEF])(-?\d*\.?\d+)')
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            if line.startswith('M486 S'):
                m = re.match(r'M486 S(-?\d+)', line)
                if m:
                    label = None if m.group(1) == '-1' else 'id ' + m.group(1)
                continue
            if line.startswith('M486 A'):
                if label is not None:
                    names[label] = line[6:].strip()
                continue
            if line.startswith('; stop printing object'):
                label = None
                continue
            if line.startswith('; printing object '):
                label = line[len('; printing object '):].strip()
                continue
            if line.startswith(';TYPE:'):
                kind = line[6:].strip()
                continue
            if line.startswith('M82'):
                e_abs = True
            elif line.startswith('M83'):
                e_abs = False
            if not (line.startswith('G1 ') or line.startswith('G0 ')):
                continue
            code = line.split(';', 1)[0]
            vals = dict(num.findall(code))
            nx = float(vals.get('X', x))
            ny = float(vals.get('Y', y))
            nz = float(vals.get('Z', z))
            extruding = False
            if 'E' in vals:
                e = float(vals['E'])
                de = e - last_e if e_abs else e
                last_e = e if e_abs else last_e
                extruding = de > 0 and ('X' in vals or 'Y' in vals)
            x, y, z = nx, ny, nz
            # Extrusions outside of an object (the purge line of the start G-code) are skipped.
            if not extruding or label is None or kind == 'Custom':
                continue
            if first_layer_z is None:
                first_layer_z = z
            if cur is None or (z < cur['zmax'] - 1.0 and z <= first_layer_z + 0.05):
                cur = {'label': label, 'points': [], 'zmax': z, 'zstart': z}
                objects.append(cur)
            cur['zmax'] = max(cur['zmax'], z)
            cur['points'].append((x, y, z))
    return objects


def name(o):
    return names.get(o['label'], o['label'])


def main():
    gcode, geometries, model = sys.argv[1:4]
    slices = slices_of(geometries, model)
    objects = read_objects(gcode)
    print('Objects in G-code order (Z restarts):')
    for i, o in enumerate(objects):
        print('  %d. %s: first layer Z %.2f, height %.2f mm' % (i + 1, name(o), o['zstart'], o['zmax']))
    violations = 0
    for j, later in enumerate(objects):
        nozzle = later['points'][::max(1, len(later['points']) // 1500)]
        for i in range(j):
            done = objects[i]
            for height, kind, polygons in slices:
                if done['zmax'] <= height:
                    continue
                above = [(px, py) for (px, py, pz) in done['points'] if pz > height]
                above = above[::max(1, len(above) // 1500)]
                hit = None
                for poly in polygons:
                    xs = [p[0] for p in poly]
                    ys = [p[1] for p in poly]
                    bx0, bx1, by0, by1 = min(xs), max(xs), min(ys), max(ys)
                    for (qx, qy) in above:
                        for (nx, ny, _) in nozzle:
                            dx, dy = nx - qx, ny - qy
                            if bx0 <= dx <= bx1 and by0 <= dy <= by1 and inside(poly, dx, dy):
                                hit = (qx, qy, nx, ny)
                                break
                        if hit:
                            break
                    if hit:
                        break
                if hit:
                    violations += 1
                    print('V4 VIOLATION: the %s slice at %.0f mm hits %s (%.1f mm tall, point %.1f,%.1f) '
                          'while %s is printed (nozzle at %.1f,%.1f)' % (
                              kind, height, name(done), done['zmax'], hit[0], hit[1], name(later), hit[2], hit[3]))
    print('Closest approach of each slice to a finished object taller than the slice '
          '(mm, negative = hit; sampled points):')
    for j, later in enumerate(objects):
        for i in range(j):
            done = objects[i]
            for height, kind, polygons in slices:
                if done['zmax'] <= height:
                    continue
                print('  %s slice at %.0f mm, %s printed after %s: %.1f' % (
                    kind, height, name(later), name(done), margin(done, later, height, polygons)))
    print('V4: %s' % ('FAIL, %d violation(s)' % violations if violations
                      else 'OK, no finished object is in the reach of a slice of the extruder or gantry model'))
    return 1 if violations else 0


if __name__ == '__main__':
    sys.exit(main())
