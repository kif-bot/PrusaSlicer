#!/usr/bin/env python3
"""Wall paths and length, and solid infill length, of a G-code over the whole print (#276 r2).

Usage: python3 -B wallsum.py <gcode>...
One line per G-code: wall paths (external perimeter + perimeter), wall length m, solid infill m, bridge infill m.
"""
import sys

from gpaths import parse


def main():
    for path in sys.argv[1:]:
        paths, walls, solid, bridge, last = 0, 0., 0., 0., None
        for z, tool, kind, x0, y0, x1, y1, _f in parse(path):
            length = ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5
            if kind in ("External perimeter", "Perimeter"):
                if last != (z, tool, kind, round(x0, 3), round(y0, 3)):
                    paths += 1
                walls += length
                last = (z, tool, kind, round(x1, 3), round(y1, 3))
            else:
                last = None
                if kind == "Solid infill":
                    solid += length
                elif kind == "Bridge infill":
                    bridge += length
        print(f"{path.split('/')[-3]}/{path.split('/')[-1]}: wall paths {paths}, walls {walls / 1000:.2f} m, "
              f"solid infill {solid / 1000:.2f} m, bridge infill {bridge / 1000:.2f} m")


if __name__ == "__main__":
    main()
