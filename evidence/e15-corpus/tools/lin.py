#!/usr/bin/env python3
"""usage: lin.py IN.gcode OUT.gcode -> the G-code with every G2/G3 arc (I/J centre form, XY plane) replaced by G1 chords
at most 0.1 mm long (and at most 5 degrees each); E is split by length (relative E, M83) or interpolated (absolute, M82).
Other lines are copied unchanged."""
import sys, re, math
TOK = re.compile(r'([A-Z])([-+]?[\d.]+)')
def main(src, dst):
    x = y = None; e_abs = False; e = 0.
    with open(src, errors='replace') as fi, open(dst, 'w') as fo:
        for line in fi:
            code = line.split(';')[0].strip()
            if code.startswith('M82'): e_abs = True
            elif code.startswith('M83'): e_abs = False
            if code.startswith(('G2 ', 'G3 ')) and x is not None:
                p = {k: float(v) for k, v in TOK.findall(code[3:])}
                nx, ny = p.get('X', x), p.get('Y', y)
                cx, cy = x + p.get('I', 0.), y + p.get('J', 0.)
                r = math.hypot(x - cx, y - cy)
                a0 = math.atan2(y - cy, x - cx); a1 = math.atan2(ny - cy, nx - cx)
                d = a1 - a0
                if code.startswith('G2'):
                    d = -((-d) % (2 * math.pi)) or -2 * math.pi
                else:
                    d = d % (2 * math.pi) or 2 * math.pi
                n = max(1, int(math.ceil(max(abs(d) * r / 0.1, abs(d) / math.radians(5)))))
                comment = (';' + line.split(';', 1)[1].rstrip('\n')) if ';' in line else ''
                for i in range(1, n + 1):
                    t = i / n
                    px, py = (nx, ny) if i == n else (cx + r * math.cos(a0 + d * t), cy + r * math.sin(a0 + d * t))
                    parts = [f'G1 X{px:.4f} Y{py:.4f}']
                    if 'Z' in p and i == n: parts.append(f'Z{p["Z"]}')
                    if 'E' in p:
                        parts.append(f'E{(e + (p["E"] - e) * t) if e_abs else p["E"] / n:.6f}')
                    if 'F' in p and i == 1: parts.append(f'F{p["F"]:g}')
                    fo.write(' '.join(parts) + (comment if i == n else '') + '\n')
                x, y = nx, ny
                if 'E' in p and e_abs: e = p['E']
                continue
            fo.write(line)
            if code.startswith(('G0 ', 'G1 ', 'G92')):
                p = {k: float(v) for k, v in TOK.findall(code[3:])}
                if not code.startswith('G92'):
                    x, y = p.get('X', x), p.get('Y', y)
                if 'E' in p and e_abs: e = p['E']
main(sys.argv[1], sys.argv[2])
