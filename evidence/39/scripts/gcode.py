"""Minimal G-code move parser for the E39 triage (handles G0/G1/G2/G3, M82/M83, G92, G90/G91)."""
import math
import re

WORD = re.compile(r"([A-Z])([-+]?[0-9]*\.?[0-9]+)")


class Move:
    __slots__ = ("line", "lineno", "kind", "x0", "y0", "z0", "x1", "y1", "z1", "e", "length", "role", "layer_z", "f", "retracted")

    def __repr__(self):
        return "Move(%d %s (%.3f,%.3f,%.3f)->(%.3f,%.3f,%.3f) e=%.5f L=%.3f %s)" % (
            self.lineno, self.kind, self.x0, self.y0, self.z0, self.x1, self.y1, self.z1, self.e, self.length, self.role)


def arc_length(x0, y0, x1, y1, i, j, cw):
    cx, cy = x0 + i, y0 + j
    r = math.hypot(i, j)
    a0 = math.atan2(y0 - cy, x0 - cx)
    a1 = math.atan2(y1 - cy, x1 - cx)
    d = a1 - a0
    if cw:
        while d >= 0:
            d -= 2 * math.pi
    else:
        while d <= 0:
            d += 2 * math.pi
    return abs(d) * r


def parse(path):
    moves = []
    x = y = z = 0.0
    e_rel = True
    xyz_abs = True
    role = None
    layer_z = None
    f = 0.0
    e_abs = 0.0
    retracted = 0.0  # amount of filament currently retracted (positive)
    with open(path, errors="replace") as fh:
        for lineno, raw in enumerate(fh, 1):
            line = raw.rstrip("\n")
            if line.startswith(";"):
                if line.startswith(";TYPE:"):
                    role = line[6:].strip()
                elif line.startswith(";Z:"):
                    layer_z = float(line[3:])
                continue
            code = line.split(";", 1)[0].strip()
            if not code:
                continue
            head = code.split()[0]
            if head == "M83":
                e_rel = True
                continue
            if head == "M82":
                e_rel = False
                continue
            if head == "G90":
                xyz_abs = True
                continue
            if head == "G91":
                xyz_abs = False
                continue
            if head == "G92":
                wg = dict((k, float(v)) for k, v in WORD.findall(code[3:]))
                if "E" in wg:
                    e_abs = wg["E"]
                continue
            if head not in ("G0", "G1", "G2", "G3"):
                continue
            w = dict((k, float(v)) for k, v in WORD.findall(code[len(head):]))
            nx = (w["X"] if xyz_abs else x + w["X"]) if "X" in w else x
            ny = (w["Y"] if xyz_abs else y + w["Y"]) if "Y" in w else y
            nz = (w["Z"] if xyz_abs else z + w["Z"]) if "Z" in w else z
            if "E" in w:
                if e_rel:
                    e = w["E"]
                else:
                    e = w["E"] - e_abs
                    e_abs = w["E"]
            else:
                e = 0.0
            if "F" in w:
                f = w["F"]
            m = Move()
            m.line, m.lineno, m.kind = line, lineno, head
            m.x0, m.y0, m.z0, m.x1, m.y1, m.z1 = x, y, z, nx, ny, nz
            m.e, m.role, m.layer_z, m.f = e, role, layer_z, f
            if head in ("G2", "G3") and ("I" in w or "J" in w):
                m.length = arc_length(x, y, nx, ny, w.get("I", 0.0), w.get("J", 0.0), head == "G2")
            else:
                m.length = math.sqrt((nx - x) ** 2 + (ny - y) ** 2 + (nz - z) ** 2)
            xy_len = math.hypot(nx - x, ny - y)
            if e < 0:
                retracted += -e
            elif e > 0 and xy_len < 1e-9:
                retracted = max(0.0, retracted - e)  # deretraction
            m.retracted = retracted
            moves.append(m)
            x, y, z = nx, ny, nz
    return moves


def is_extrusion(m):
    return m.e > 0 and math.hypot(m.x1 - m.x0, m.y1 - m.y0) > 1e-9


def blocks(moves, role_filter):
    """Contiguous runs of extruding moves with the given role. Returns list of lists of moves."""
    out = []
    cur = []
    for m in moves:
        if is_extrusion(m) and m.role == role_filter:
            if cur and (abs(m.x0 - cur[-1].x1) > 1e-6 or abs(m.y0 - cur[-1].y1) > 1e-6):
                out.append(cur)
                cur = []
            cur.append(m)
        elif is_extrusion(m) or math.hypot(m.x1 - m.x0, m.y1 - m.y0) > 1e-6:
            if cur:
                out.append(cur)
                cur = []
    if cur:
        out.append(cur)
    return out
