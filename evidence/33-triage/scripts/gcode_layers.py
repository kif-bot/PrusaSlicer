#!/usr/bin/env python3
"""Per-layer extrusion length by role from a text G-code (standard library only).

Handles absolute/relative E, G92, ;TYPE:, ;LAYER_CHANGE / ;Z:, and G2/G3 with I/J (arc
length from the centre, counted as one move), so it is also correct when arc fitting is on.
Prints one JSON object: layers [{z, roles: {role: mm}}], max_z, and flagged layers where the
inner "Perimeter" length falls below 50 % of the median of the 3 layers on either side while
"Solid infill" rises above twice its neighbourhood median (the #280 symptom).
Usage: gcode_layers.py <file.gcode>
"""
import json, math, re, statistics, sys

NUM = re.compile(r"([A-Z])([-+]?\d*\.?\d+)")

def parse(path):
    layers, cur, role = [], None, ""
    x = y = z = e = 0.0
    rel = False; max_z = 0.0
    for raw in open(path, errors="replace"):
        line = raw.strip()
        if line.startswith(";"):
            c = line[1:].strip()
            if c.startswith("TYPE:"):
                role = c[5:].strip()
            elif c == "LAYER_CHANGE":
                cur = {"z": None, "roles": {}}; layers.append(cur)
            elif c.startswith("Z:") and cur is not None and cur["z"] is None:
                cur["z"] = float(c[2:])
            continue
        code = line.split(";", 1)[0].strip()
        if not code:
            continue
        w = code.split()[0]
        if w == "M83": rel = True; continue
        if w == "M82": rel = False; continue
        a = dict((k, float(v)) for k, v in NUM.findall(code[len(w):]))
        if w == "G92":
            if "E" in a: e = a["E"]
            continue
        if w not in ("G0", "G1", "G2", "G3"):
            continue
        nx, ny, nz = a.get("X", x), a.get("Y", y), a.get("Z", z)
        de = 0.0
        if "E" in a:
            de = a["E"] if rel else a["E"] - e
            e = e + a["E"] if rel else a["E"]
        if w in ("G2", "G3") and ("I" in a or "J" in a):
            cx, cy = x + a.get("I", 0.0), y + a.get("J", 0.0)
            r = math.hypot(x - cx, y - cy)
            a0, a1 = math.atan2(y - cy, x - cx), math.atan2(ny - cy, nx - cx)
            d = a1 - a0
            if w == "G2":
                d = d if d < 0 else d - 2 * math.pi
            else:
                d = d if d > 0 else d + 2 * math.pi
            length = abs(d) * r
        else:
            length = math.hypot(nx - x, ny - y)
        if de > 0 and length > 0 and cur is not None:
            cur["roles"][role] = cur["roles"].get(role, 0.0) + length
            max_z = max(max_z, nz)
        x, y, z = nx, ny, nz
    return layers, max_z

def flag(layers):
    out = []
    per = [l["roles"].get("Perimeter", 0.0) for l in layers]
    sol = [l["roles"].get("Solid infill", 0.0) for l in layers]
    for i in range(len(layers)):
        nb = [j for j in range(i - 3, i + 4) if 0 <= j < len(layers) and j != i]
        if len(nb) < 4:
            continue
        mp = statistics.median(per[j] for j in nb); ms = statistics.median(sol[j] for j in nb)
        if mp > 0 and per[i] < 0.5 * mp and sol[i] > 2 * max(ms, 1.0):
            out.append({"z": layers[i]["z"], "perimeter": round(per[i], 1), "perimeter_median": round(mp, 1),
                        "solid": round(sol[i], 1), "solid_median": round(ms, 1)})
    return out

def main():
    layers, max_z = parse(sys.argv[1])
    for l in layers:
        l["roles"] = {k: round(v, 2) for k, v in l["roles"].items()}
    print(json.dumps({"layers": layers, "n_layers": len(layers), "max_z": max_z, "flagged": flag(layers)}))

if __name__ == "__main__":
    main()
