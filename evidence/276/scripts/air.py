#!/usr/bin/env python3
"""Extrusions printed over nothing: for every extrusion of a layer, the length that has no extrusion of the layer
below under it (#276).

Usage: python3 -B air.py [--from-z Z] <file.gcode>...

The layers are the `;Z:` markers of the G-code. The layer below is rasterized on a 0.1 mm grid: every extrusion of it
(except the wipe tower, skirt and brim) covers its width (`;WIDTH:`, or 0.45 mm). An extrusion point of the layer
above is supported when a covered cell is within 0.1 mm of it. Bridges are expected to be over nothing; they are
listed, not counted as a defect.

Prints, per file: the extruded length and the unsupported length per extrusion type and tool (layers above the
first), then the layers with the most unsupported length that is not a bridge.
"""
import collections
import math
import re
import sys

import numpy as np

WORD = re.compile(r"([A-Z])(-?[\d.]+)")
CELL = 0.1
SKIP = ("Wipe tower", "Skirt", "Skirt/Brim", "Brim")
BRIDGES = ("Bridge infill", "Internal bridge infill", "Overhang perimeter")


def layers(path):
    """Yields (z, [(type, tool, x0, y0, x1, y1, width)]) per layer."""
    relative = False
    pos = {"X": 0.0, "Y": 0.0, "E": 0.0}
    kind, tool, width, z = "none", 0, 0.45, None
    segs = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for raw in f:
            line = raw.rstrip("\n")
            if line.startswith(";Z:"):
                if z is not None:
                    yield z, segs
                z, segs = float(line[3:]), []
                continue
            if line.startswith(";TYPE:"):
                kind = line[6:]
                continue
            if line.startswith(";WIDTH:"):
                width = float(line[7:])
                continue
            code = line.split(";")[0].strip()
            if not code:
                continue
            if code.startswith("M83"):
                relative = True
            elif code.startswith("M82"):
                relative = False
            elif re.match(r"^T\d+$", code):
                tool = int(code[1:])
            elif code.startswith("G92"):
                for k, v in WORD.findall(code[3:]):
                    if k == "E":
                        pos["E"] = float(v)
            elif re.match(r"^G[0-3]\b", code):
                words = dict(WORD.findall(code[2:]))
                x = float(words.get("X", pos["X"]))
                y = float(words.get("Y", pos["Y"]))
                e = 0.0
                if "E" in words:
                    ev = float(words["E"])
                    e = ev if relative else ev - pos["E"]
                    pos["E"] = pos["E"] + ev if relative else ev
                if e > 0 and (x, y) != (pos["X"], pos["Y"]) and z is not None:
                    segs.append((kind, tool, pos["X"], pos["Y"], x, y, width))
                pos["X"], pos["Y"] = x, y
    if z is not None:
        yield z, segs


def samples(seg, step=CELL):
    _, _, x0, y0, x1, y1, _ = seg
    n = max(1, int(math.hypot(x1 - x0, y1 - y0) / step))
    t = (np.arange(n) + 0.5) / n
    return np.stack([x0 + (x1 - x0) * t, y0 + (y1 - y0) * t], axis=1), math.hypot(x1 - x0, y1 - y0) / n


def raster(segs, shape):
    grid = np.zeros(shape, dtype=bool)
    for seg in segs:
        if seg[0] in SKIP:
            continue
        pts, _ = samples(seg)
        r = int(math.ceil(seg[6] / 2 / CELL))
        ij = np.round(pts / CELL).astype(int)
        for di in range(-r, r + 1):
            for dj in range(-r, r + 1):
                if (di * di + dj * dj) * CELL * CELL <= (seg[6] / 2) ** 2:
                    i = np.clip(ij[:, 0] + di, 0, shape[0] - 1)
                    j = np.clip(ij[:, 1] + dj, 0, shape[1] - 1)
                    grid[i, j] = True
    # Tolerance: a cell next to a covered one counts as covered.
    g = grid.copy()
    g[1:, :] |= grid[:-1, :]
    g[:-1, :] |= grid[1:, :]
    g[:, 1:] |= grid[:, :-1]
    g[:, :-1] |= grid[:, 1:]
    return g


def analyse(path, from_z):
    shape = (int(500 / CELL), int(500 / CELL))
    total = collections.Counter()
    air = collections.Counter()
    per_layer = []
    below = None
    for z, segs in layers(path):
        if below is not None and z >= from_z:
            grid = raster(below, shape)
            layer_air = collections.Counter()
            for seg in segs:
                if seg[0] in SKIP:
                    continue
                pts, dl = samples(seg)
                ij = np.clip(np.round(pts / CELL).astype(int), 0, shape[0] - 1)
                unsupported = (~grid[ij[:, 0], ij[:, 1]]).sum() * dl
                total[(seg[0], seg[1])] += len(pts) * dl
                air[(seg[0], seg[1])] += unsupported
                if seg[0] not in BRIDGES:
                    layer_air[(seg[0], seg[1])] += unsupported
            per_layer.append((sum(layer_air.values()), z, layer_air))
        below = segs
    return total, air, per_layer


def main():
    args = sys.argv[1:]
    from_z = 0.0
    if args and args[0] == "--from-z":
        from_z, args = float(args[1]), args[2:]
    for path in args:
        total, air, per_layer = analyse(path, from_z)
        print(f"## {path.split('/')[-1]}")
        print("| type | tool | length mm | unsupported mm | unsupported % |")
        print("|---|---|---|---|---|")
        for key in sorted(total):
            pct = 100 * air[key] / total[key] if total[key] else 0
            print(f"| {key[0]} | T{key[1]} | {total[key]:.0f} | {air[key]:.0f} | {pct:.1f} |")
        nb = sum(v for k, v in air.items() if k[0] not in BRIDGES)
        print(f"\nunsupported, not a bridge: {nb:.0f} mm")
        worst = sorted(per_layer, key=lambda x: -x[0])[:5]
        print("worst layers: " + "; ".join(
            f"z {z:.2f}: {s:.0f} mm (" + ", ".join(f"{k[0]} T{k[1]} {v:.0f}" for k, v in la.most_common(3)) + ")"
            for s, z, la in worst if s > 0.5) + "\n")


if __name__ == "__main__":
    main()
