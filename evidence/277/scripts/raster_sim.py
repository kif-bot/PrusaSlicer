#!/usr/bin/env python3
"""A port of master's line_rasterization() (GCode/ConflictChecker.cpp) to find lines whose voxel walk does not end.

Usage: python3 -B raster_sim.py [--random N] [--seed S]

C++ integer division truncates toward zero: `trunc_div` reproduces it. The walk is stopped after LIMIT voxels (the
C++ code has no limit in a Release build). Prints the lines that hit the limit, by class.
"""
import math
import random
import sys

D = 1_000_000  # scale_(1): 1 mm in scaled coordinates
LIMIT = 100_000


def trunc_div(a, b):
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def master(a, b, xdist=D, ydist=D):
    cur = [trunc_div(a[0], xdist), trunc_div(a[1], ydist)]
    last = (trunc_div(b[0], xdist), trunc_div(b[1], ydist))
    rx, ry = b[0] - a[0], b[1] - a[1]
    sx = 1.0 if rx >= 0 else -1.0
    sy = 1.0 if ry >= 0 else -1.0
    nbx = (cur[0] + sx) * xdist
    nby = (cur[1] + sy) * ydist
    if sx < 0:
        nbx += xdist
    if sy < 0:
        nby += ydist
    tmx = (nbx - a[0]) / rx if rx != 0 else math.inf
    tmy = (nby - a[1]) / ry if ry != 0 else math.inf
    tdx = float(xdist) / rx * sx if rx != 0 else math.inf
    tdy = float(ydist) / ry * sy if ry != 0 else math.inf
    res = [tuple(cur)]
    tx, ty = tmx, tmy
    while tuple(cur) != last:
        if last[0] == cur[0]:
            i = cur[1]
            while i != last[1]:
                cur[1] += int(sy)
                res.append(tuple(cur))
                i += int(sy)
                if len(res) >= LIMIT:
                    return res, False
            break
        if last[1] == cur[1]:
            i = cur[0]
            while i != last[0]:
                cur[0] += int(sx)
                res.append(tuple(cur))
                i += int(sx)
                if len(res) >= LIMIT:
                    return res, False
            break
        if tx < ty:
            cur[0] += int(sx)
            tx += tdx
        else:
            cur[1] += int(sy)
            ty += tdy
        res.append(tuple(cur))
        if len(res) >= LIMIT:
            return res, False
    return res, True


def main():
    n = int(sys.argv[sys.argv.index("--random") + 1]) if "--random" in sys.argv else 20000
    seed = int(sys.argv[sys.argv.index("--seed") + 1]) if "--seed" in sys.argv else 1
    rnd = random.Random(seed)
    classes = {
        # Both ends in positive coordinates, anywhere.
        "positive": lambda: [(rnd.randint(0, 300 * D), rnd.randint(0, 300 * D)) for _ in range(2)],
        # Positive, ends near voxel corners (within 10 units).
        "positive near corners": lambda: [(rnd.randint(0, 300) * D + rnd.randint(-10, 10),
                                           rnd.randint(0, 300) * D + rnd.randint(-10, 10)) for _ in range(2)],
        # Exact diagonals, positive.
        "positive diagonals": lambda: (lambda x, y, k, s: [(x, y), (x + s[0] * k, y + s[1] * k)])(
            rnd.randint(10 * D, 200 * D), rnd.randint(10 * D, 200 * D), rnd.randint(1, 5 * D),
            (rnd.choice((-1, 1)), rnd.choice((-1, 1)))),
        # One or both ends in negative coordinates.
        "negative": lambda: [(rnd.randint(-20 * D, 20 * D), rnd.randint(-20 * D, 20 * D)) for _ in range(2)],
    }
    for name, gen in classes.items():
        bad = []
        for _ in range(n):
            a, b = gen()
            _, ok = master(a, b)
            if not ok:
                bad.append((a, b))
        print(f"{name}: {len(bad)} of {n} do not end; first: {bad[:3]}")


if __name__ == "__main__":
    main()
