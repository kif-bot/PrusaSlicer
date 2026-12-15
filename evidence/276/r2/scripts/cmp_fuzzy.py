#!/usr/bin/env python3
"""Compare two G-codes of a print with fuzzy skin, whose wall points are random in every run (#276 r2).

Usage: python3 -B cmp_fuzzy.py <a.gcode> <b.gcode>

Fuzzy skin moves the points of the fuzzy walls by random amounts (std::random_device), so two runs of one binary
differ. Compared instead, per layer z and tool:
- every extrusion that is not a wall (infill, bridges, ...): the multiset of its segments, rounded to 0.01 mm and
  without direction; the order of the paths may follow the random end of a wall, so it is not compared;
- the walls (external perimeter, perimeter): the number of paths and the length (the fuzzy points lengthen them).
Prints the differences and a last line `walls paths identical: yes/no, other extrusion identical: yes/no,
max wall length difference: x %`.
"""
import sys
from collections import Counter, defaultdict

from gpaths import parse

WALLS = ("External perimeter", "Perimeter")


def load(path):
    segments = defaultdict(Counter)
    wall_paths = Counter()
    wall_length = defaultdict(float)
    last = None
    for z, tool, kind, x0, y0, x1, y1, _feedrate in parse(path):
        key = (round(z, 3), tool, kind)
        if kind in WALLS:
            if last != (key, round(x0, 3), round(y0, 3)):
                wall_paths[key] += 1
            wall_length[key] += ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5
            last = (key, round(x1, 3), round(y1, 3))
        else:
            a, b = (round(x0, 2), round(y0, 2)), (round(x1, 2), round(y1, 2))
            segments[key][min(a, b) + max(a, b)] += 1
            last = None
    return segments, wall_paths, wall_length


def main():
    sa, pa, la = load(sys.argv[1])
    sb, pb, lb = load(sys.argv[2])
    other_same = True
    for key in sorted(set(sa) | set(sb)):
        if sa[key] != sb[key]:
            other_same = False
            print(f"other extrusion differs at z {key[0]} T{key[1]} {key[2]}: "
                  f"{sum((sa[key] - sb[key]).values())} segments only in a, {sum((sb[key] - sa[key]).values())} only in b")
    paths_same = pa == pb
    for key in sorted(set(pa) | set(pb)):
        if pa[key] != pb[key]:
            print(f"wall paths differ at z {key[0]} T{key[1]} {key[2]}: {pa[key]} against {pb[key]}")
    worst = 0.
    for key in set(la) | set(lb):
        a, b = la.get(key, 0.), lb.get(key, 0.)
        if max(a, b) > 0:
            worst = max(worst, abs(a - b) / max(a, b) * 100.)
    print(f"walls paths identical: {'yes' if paths_same else 'no'}, other extrusion identical: "
          f"{'yes' if other_same else 'no'}, max wall length difference: {worst:.1f} %")


if __name__ == "__main__":
    main()
