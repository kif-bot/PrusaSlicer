#!/usr/bin/env python3
"""#177: travel added between two G-code outputs.

Travel is every XY move (G0/G1) that extrudes nothing (no E or E <= 0, relative E), between the first and the last
layer change. Per file: the travel length in mm, the number of travel runs (consecutive travel moves count once) and
the number of retractions (moves with E < 0 and no XY). Usage: travel.py <base dir> <head dir> [<case>...]
Prints a markdown table for the files that differ in travel."""
import math
import re
import sys
from pathlib import Path

WORD = re.compile(r'([XYZEF])(-?\d*\.?\d+)')


def travel(path):
    x = y = None
    length = 0.0
    runs = 0
    retracts = 0
    in_travel = False
    started = False
    with open(path, 'r', errors='replace') as f:
        for line in f:
            if line.startswith(';LAYER_CHANGE'):
                started = True
                continue
            code = line.split(';', 1)[0].strip()
            if not code or code[0] != 'G':
                continue
            cmd = code.split(None, 1)[0]
            if cmd not in ('G0', 'G1', 'G2', 'G3'):
                continue
            words = dict(WORD.findall(code))
            nx = float(words['X']) if 'X' in words else x
            ny = float(words['Y']) if 'Y' in words else y
            e = float(words['E']) if 'E' in words else 0.0
            moves_xy = (nx, ny) != (x, y) and x is not None and nx is not None
            if started and cmd in ('G0', 'G1'):
                if moves_xy and e <= 0:
                    length += math.hypot(nx - x, ny - y)
                    if not in_travel:
                        runs += 1
                    in_travel = True
                elif moves_xy:
                    in_travel = False
                elif e < 0:
                    retracts += 1
            elif moves_xy:
                in_travel = False
            x, y = nx, ny
    return length, runs, retracts


def main():
    base, head = Path(sys.argv[1]), Path(sys.argv[2])
    names = sys.argv[3:] or sorted(p.name for p in head.glob('*.gcode'))
    print('| output | travel (mm) | travel runs | retractions |')
    print('|---|---|---|---|')
    for name in names:
        name = name if name.endswith('.gcode') else name + '.gcode'
        b, h = travel(base / name), travel(head / name)
        if b == h:
            continue
        print(f'| {name[:-6]} | {b[0]:.1f} → {h[0]:.1f} ({h[0] - b[0]:+.1f}) | {b[1]} → {h[1]} | {b[2]} → {h[2]} |')


if __name__ == '__main__':
    main()
