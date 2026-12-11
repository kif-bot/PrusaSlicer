#!/usr/bin/env python3
"""#879: extrusion length per role in each wall of the walls plate (41 walls, 0.50-2.50 mm, as gen_models.py
lays them out, centred at 125, 105) on one layer, for several G-code files side by side.

Usage: python3 -B walls_layer.py <z> <min width> <max width> <label=gcode> [<label=gcode> ...]
"""
import sys
from collections import Counter

from compare_879 import segments


def per_wall(path, z0):
    dx, dy = 125 - 32.2 / 2, 105 - 105 / 2
    walls = []
    for i in range(41):
        t = 0.5 + 0.05 * i
        col, row = i % 7, i // 7
        walls.append((round(t, 2), (col * 5 + dx, row * 18 + dy, col * 5 + dx + t, row * 18 + dy + 15)))
    out = {t: Counter() for t, _ in walls}
    for z, role, x0, y0, x1, y1 in segments(path):
        if role is None or z is None or abs(z - z0) > 1e-3:
            continue
        mx, my = (x0 + x1) / 2, (y0 + y1) / 2
        for t, (a, b, c, d) in walls:
            if a - 0.05 <= mx <= c + 0.05 and b - 0.05 <= my <= d + 0.05:
                out[t][role] += ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5
                break
    return out


def main():
    z0, wmin, wmax = map(float, sys.argv[1:4])
    files = [a.split("=", 1) for a in sys.argv[4:]]
    tables = [(label, per_wall(path, z0)) for label, path in files]
    print(f"Layer z = {z0}: mm per role in each wall\n")
    print("| width mm | " + " | ".join(label for label, _ in tables) + " |")
    print("|---|" + "---|" * len(tables))
    for t in sorted(tables[0][1]):
        if wmin <= t <= wmax:
            cells = ["; ".join(f"{r} {v:.1f}" for r, v in sorted(tab[t].items())) for _, tab in tables]
            print(f"| {t:.2f} | " + " | ".join(cells) + " |")


if __name__ == "__main__":
    main()
