#!/usr/bin/env python3
"""#175 fold-back metric: extrusions that run back over themselves.

A run is a sequence of consecutive extruding G1 moves of one ;TYPE, on one layer, with no travel in between
(;WIDTH changes do not split it). A move folds back if it is antiparallel to an earlier move of the same run
(cos < -0.98) and lies on it: its middle is within --tol mm of that move's line, and the two overlap along it.
A single fold is a stretch of consecutive folding moves; its length is the part of them that lies on earlier moves.
A single fold longer than --min mm (default 1) counts as a fold-back. A run whose folds are all shorter but add up
to more than --min mm (short spurs, for example at junctions) is listed separately as a spur run.

G2/G3 arcs are not followed: slice with arc fitting disabled. The script stops if it finds one.

Usage: python3 -B foldback.py [--min 1.0] [--tol 0.15] [--md out.md] <gcode> [<gcode> ...]
Prints one summary line per file, then one line per fold-back and per spur run: layer z, role, start, lengths.
"""
import argparse
import re
import sys
from pathlib import Path

import numpy as np

COS_LIMIT = -0.98
MOVE = re.compile(r"([XYZEF])([-+]?\d*\.?\d+)")


def runs(path):
    """Yield (z, role, points) for every extrusion run of the file."""
    z, role, x, y = None, "", 0.0, 0.0
    cur = []
    with open(path) as f:
        for line in f:
            if line.startswith(";Z:"):
                if len(cur) > 1:
                    yield z, role, cur
                cur, z = [], float(line[3:])
            elif line.startswith(";TYPE:"):
                if len(cur) > 1:
                    yield z, role, cur
                cur, role = [], line[6:].strip()
            elif line.startswith(("G2 ", "G3 ")):  # not G28 and the like
                sys.exit(f"{path}: G2/G3 arc found; slice with arc fitting disabled")
            elif line.startswith(("G1 ", "G0 ")):
                d = dict(MOVE.findall(line.split(";")[0]))
                nx, ny = float(d.get("X", x)), float(d.get("Y", y))
                extruding = line.startswith("G1") and float(d.get("E", 0.0)) > 0.0
                if extruding and (nx, ny) != (x, y):
                    if not cur:
                        cur = [(x, y)]
                    cur.append((nx, ny))
                elif (nx, ny) != (x, y) or float(d.get("E", 0.0)) < 0.0:
                    if len(cur) > 1:
                        yield z, role, cur
                    cur = []
                x, y = nx, ny
    if len(cur) > 1:
        yield z, role, cur


def folded_length(points, tol):
    """Folded length of one run, in mm: (total, longest single fold, start of the longest fold).
    A single fold is a stretch of consecutive folding moves; separate short spurs add to the total only."""
    p = np.asarray(points, dtype=float)
    a, b = p[:-1], p[1:]
    d = b - a
    ln = np.linalg.norm(d, axis=1)
    keep = ln > 1e-9
    a, b, d, ln = a[keep], b[keep], d[keep], ln[keep]
    u = d / ln[:, None]
    total, longest, start = 0.0, 0.0, None
    group, group_start, last = 0.0, None, -2
    for j in range(1, len(a)):
        ui, ai, li = u[:j], a[:j], ln[:j]
        anti = ui @ u[j] < COS_LIMIT
        if not anti.any():
            continue
        ui, ai, li = ui[anti], ai[anti], li[anti]
        mid = (a[j] + b[j]) / 2
        rel = mid - ai
        lateral = np.abs(rel[:, 0] * ui[:, 1] - rel[:, 1] * ui[:, 0])
        # Overlap of move j, projected on each earlier move's line, with that move.
        t0 = np.einsum("ij,ij->i", a[j] - ai, ui)
        t1 = np.einsum("ij,ij->i", b[j] - ai, ui)
        lo, hi = np.minimum(t0, t1), np.maximum(t0, t1)
        overlap = np.clip(np.minimum(hi, li) - np.maximum(lo, 0.0), 0.0, None)
        overlap[lateral > tol] = 0.0
        # The earlier moves follow each other along the path, so their overlaps with move j do not overlap:
        # add them up, but never count more than move j itself.
        covered = min(float(overlap.sum()), float(ln[j]))
        if covered > 0.0:
            total += covered
            if j != last + 1:
                group, group_start = 0.0, a[j]
            group += covered
            last = j
            if group > longest:
                longest, start = group, group_start
    return total, longest, start


def self_test():
    # Out 9 mm along x and back on the same line, then away: 9 mm folded. A closed square: nothing folded.
    out_and_back = [(0, 0), (4, 0), (9, 0), (5, 0.05), (0, 0.05), (0, 5)]
    square = [(0, 0), (10, 0), (10, 10), (0, 10), (0, 0)]
    hairpin_apart = [(0, 0), (9, 0), (9, 0.5), (0, 0.5)]  # 0.5 mm apart: two beads side by side, not a fold
    # Three 0.4 mm spurs along one path: 1.2 mm in total, but no single fold longer than 0.4 mm.
    spurs = [(0, 0), (5, 0), (5.4, 0), (5, 0.02), (5, 3), (5.4, 3), (5, 3.02), (5, 6), (5.4, 6), (5, 6.02), (5, 9)]
    f1, l1, _ = folded_length(out_and_back, 0.15)
    f2, _, _ = folded_length(square, 0.15)
    f3, _, _ = folded_length(hairpin_apart, 0.15)
    f4, l4, _ = folded_length(spurs, 0.15)
    assert abs(f1 - 9.0) < 1e-6 and abs(l1 - 9.0) < 1e-6, (f1, l1)
    assert f2 == 0.0 and f3 == 0.0, (f2, f3)
    assert abs(f4 - 1.2) < 1e-6 and abs(l4 - 0.4) < 1e-6, (f4, l4)
    print("self-test passed")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--min", type=float, default=1.0, help="folded length that counts as a fold-back, mm")
    ap.add_argument("--tol", type=float, default=0.15, help="lateral distance of a move from the move it retraces, mm")
    ap.add_argument("--md", help="also write a markdown table here")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("gcode", nargs="*")
    args = ap.parse_args()
    if args.self_test:
        self_test()
        return
    rows = []
    for g in args.gcode:
        folds, spurs = [], []
        for z, role, pts in runs(g):
            total, longest, start = folded_length(pts, args.tol)
            if longest > args.min:
                folds.append((z, role, start, longest, total))
            elif total > args.min:
                spurs.append((z, role, start, longest, total))
        name = Path(g).stem
        layers = len({f[0] for f in folds})
        longest = max((f[3] for f in folds), default=0.0)
        spur_max = max((f[4] for f in spurs), default=0.0)
        print(f"{name}: {len(folds)} fold-backs on {layers} layers, longest {longest:.2f} mm; "
              f"{len(spurs)} runs with only short spurs adding up to more than {args.min:g} mm (up to {spur_max:.2f} mm)")
        for kind, items in (("fold", folds), ("spurs", spurs)):
            for z, role, start, single, total in items:
                print(f"  {kind} z={z:g} {role}: from ({start[0]:.2f}, {start[1]:.2f}), longest single {single:.2f} mm, run total {total:.2f} mm")
        rows.append((name, len(folds), layers, longest, sorted({f[1] for f in folds}), len(spurs), spur_max))
    if args.md:
        lines = [f"Fold-backs: a single fold (consecutive moves antiparallel to an earlier move of the same run, cos < {COS_LIMIT}, "
                 f"within {args.tol:g} mm of it) longer than {args.min:g} mm. Spur runs: no single fold that long, but short "
                 f"spurs adding up to more than {args.min:g} mm in one run.",
                 "", "| file | fold-backs | layers | longest single fold (mm) | roles | spur runs | spur total up to (mm) |",
                 "|---|---|---|---|---|---|---|"]
        lines += [f"| {n} | {c} | {l} | {m:.2f} | {', '.join(r) or '-'} | {sc} | {sm:.2f} |" for n, c, l, m, r, sc, sm in rows]
        Path(args.md).write_text("\n".join(lines) + "\n")

if __name__ == "__main__":
    main()
