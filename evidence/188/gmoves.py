"""Extrusion moves of a G-code file as straight segments, with G2/G3 arcs (I/J centre form) split into chords of at
most 0.2 mm. Yields (z, role, x0, y0, x1, y1, extruding) for every XY move."""
import re, math
NUM = re.compile(r'([XYEIJ])([-\d.]+)')
def moves(path):
    z = None; role = None; x = y = None
    for line in open(path, errors='replace'):
        if line.startswith(';Z:'): z = round(float(line[3:]), 3); continue
        if line.startswith(';TYPE:'): role = line[6:].strip(); continue
        if not (line.startswith('G1') or line.startswith('G0') or line.startswith('G2 ') or line.startswith('G3 ')): continue
        code = line.split(';')[0]
        m = dict((k, float(v)) for k, v in NUM.findall(code))
        nx, ny = m.get('X', x), m.get('Y', y)
        ext = m.get('E', 0) > 0
        if x is not None and nx is not None and (nx, ny) != (x, y) or code.startswith(('G2', 'G3')) and x is not None:
            if code.startswith(('G2', 'G3')):
                cx, cy = x + m.get('I', 0.), y + m.get('J', 0.)
                r = math.hypot(x - cx, y - cy)
                a0 = math.atan2(y - cy, x - cx); a1 = math.atan2(ny - cy, nx - cx)
                cw = code.startswith('G2')
                d = (a0 - a1) if cw else (a1 - a0)
                while d <= 1e-9: d += 2 * math.pi
                n = max(1, int(math.ceil(r * d / 0.2)))
                px, py = x, y
                for k in range(1, n + 1):
                    a = a0 - d * k / n if cw else a0 + d * k / n
                    qx, qy = (cx + r * math.cos(a), cy + r * math.sin(a)) if k < n else (nx, ny)
                    yield z, role, px, py, qx, qy, ext
                    px, py = qx, qy
            else:
                yield z, role, x, y, nx, ny, ext
        x, y = nx, ny
