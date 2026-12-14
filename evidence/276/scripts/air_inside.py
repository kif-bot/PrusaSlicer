#!/usr/bin/env python3
"""Unsupported, non-bridge extrusion as in air.py, counted all and only inside the object (#276).

Usage: python3 -B air_inside.py <master-dir> <fix-dir> <name>...

"Inside" drops the sample points with X or Y below 50 mm. The INDX 8T G-code has extrusion that air.py places at
X0 (its parser does not follow the tool change sequence of that printer); it is outside every object of these
projects, and the same on physical paint. Run from the directory of air.py.
"""
import os
import sys

import numpy as np

import air


def count(path):
    below, total, inside = None, 0.0, 0.0
    for _, segs in air.layers(path):
        if below is not None:
            grid = air.raster(below, (5000, 5000))
            for seg in segs:
                if seg[0] in air.SKIP or seg[0] in air.BRIDGES:
                    continue
                pts, dl = air.samples(seg)
                ij = np.clip(np.round(pts / air.CELL).astype(int), 0, 4999)
                bad = ~grid[ij[:, 0], ij[:, 1]]
                total += bad.sum() * dl
                inside += (bad & (pts[:, 0] > 50) & (pts[:, 1] > 50)).sum() * dl
        below = segs
    return total, inside


def main():
    a, b, *names = sys.argv[1:]
    print("| G-code | first all | first inside | second all | second inside |")
    print("|---|---|---|---|---|")
    for name in names:
        row = [name]
        for d in (a, b):
            t, i = count(os.path.join(d, name))
            row += [f"{t:.0f}", f"{i:.0f}"]
        print("| " + " | ".join(row) + " |")


if __name__ == "__main__":
    main()
