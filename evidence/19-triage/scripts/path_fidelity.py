#!/usr/bin/env python3
"""Segment count and geometric fidelity of the external perimeter (E19 triage).

For every layer between --zmin and --zmax:
  * number of extruding G1/G2/G3 moves per role and number of width changes
    (;WIDTH: comments or E/mm changes) on perimeters;
  * deviation of the external-perimeter centre line from the ideal centre
    line, i.e. the layer outline offset inwards by half the external perimeter
    width (sampled every 0.02 mm along the path, so chord sag is included);
  * optional "wobble": for x stations along a side, the y of the external
    perimeter on every layer; max-min over layers shows layer-to-layer
    inconsistency (a prism must give identical layers).

Usage: python3 -B path_fidelity.py <gcode> <model.json> [--zmin Z] [--zmax Z]
       [--wobble-side top] [--out file.json]
"""
import argparse
import json
import math

import numpy as np
import shapely
from shapely import wkt as shp_wkt

from gcode_metrics import parse, cfg_float, polyline_len, bead_widths, PERIM_ROLES


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("gcode")
    ap.add_argument("model")
    ap.add_argument("--zmin", type=float, default=0.5)
    ap.add_argument("--zmax", type=float, default=1e9)
    ap.add_argument("--wobble-side", default="")
    ap.add_argument("--out")
    a = ap.parse_args()
    cfg, layers = parse(a.gcode)
    meta = json.load(open(a.model))
    section = shp_wkt.loads(meta["section_wkt"])
    fil_d = cfg_float(cfg, "filament_diameter", 1.75)
    fil_area = math.pi * fil_d * fil_d / 4
    ew = cfg_float(cfg, "external_perimeter_extrusion_width", 0.45)
    recs = []
    wob = {}
    for li, layer in enumerate(layers):
        if not (a.zmin <= layer["z"] <= a.zmax):
            continue
        h = layer["h"] or 0.2
        bead_widths(layer, fil_area, h)
        moves = [m for m in layer["moves"] if m["len"] > 0]
        if not moves:
            continue
        allpts = np.array([p for m in moves for p in m["pts"]])
        bx0, by0 = allpts.min(0)
        bx1, by1 = allpts.max(0)
        sx0, sy0, sx1, sy1 = section.bounds
        dx = (bx0 + bx1) / 2 - (sx0 + sx1) / 2
        dy = (by0 + by1) / 2 - (sy0 + sy1) / 2
        sec = shapely.affinity.translate(section, dx, dy)
        ideal = sec.buffer(-ew / 2, quad_segs=64).boundary
        ext = [m for m in moves if m["role"] in ("External perimeter", "Overhang perimeter")]
        per = [m for m in moves if m["role"] in PERIM_ROLES]
        rec = {"layer": li, "z": layer["z"],
               "ext_moves": len(ext), "ext_arcs": sum(m["cmd"] != "G1" for m in ext),
               "perim_moves": len(per), "perim_arcs": sum(m["cmd"] != "G1" for m in per),
               "all_moves": len(moves),
               "ext_len": round(sum(m["len"] for m in ext), 3)}
        # width changes along perimeters (rounded to 1 um of spacing)
        wch = 0
        prev = None
        for m in per:
            w = round(m["w"], 3)
            if prev is not None and w != prev:
                wch += 1
            prev = w
        rec["perim_width_changes"] = wch
        # deviation sampling
        samples = []
        for m in ext:
            pts = np.array(m["pts"])
            for k in range(len(pts) - 1):
                p, q = pts[k], pts[k + 1]
                n = max(1, int(np.linalg.norm(q - p) / 0.02))
                for s in range(n + 1):
                    samples.append(p + (q - p) * s / n)
        if samples:
            S = np.array(samples)
            d = shapely.distance(ideal, shapely.points(S))
            rec["dev_max"] = round(float(d.max()), 4)
            rec["dev_p99"] = round(float(np.percentile(d, 99)), 4)
            rec["dev_mean"] = round(float(d.mean()), 4)
            seglens = [math.dist(m["pts"][0], m["pts"][-1]) for m in ext]
            rec["ext_seg_len_median"] = round(float(np.median(seglens)), 4)
            if a.wobble_side == "top":
                # y of the external perimeter at x stations on the upper side (model coords)
                for xs in np.linspace(sx0 + 2, sx1 - 2, 147):
                    X = xs + dx
                    best = None
                    for m in ext:
                        pts = m["pts"]
                        for k in range(len(pts) - 1):
                            (ax, ay), (bx, by) = pts[k], pts[k + 1]
                            if (ax - X) * (bx - X) <= 0 and ax != bx:
                                y = ay + (by - ay) * (X - ax) / (bx - ax)
                                if best is None or y > best:
                                    best = y
                    if best is not None:
                        wob.setdefault(round(float(xs), 3), []).append(best - dy)
        recs.append(rec)
    out = {"cfg": {k: cfg.get(k) for k in ("perimeter_generator", "gcode_resolution", "arc_fitting", "resolution")},
           "layers": recs}
    if recs:
        keys = ["ext_moves", "perim_moves", "all_moves", "perim_width_changes", "dev_max", "dev_p99", "dev_mean"]
        out["summary"] = {k: round(float(np.mean([r[k] for r in recs if k in r])), 4) for k in keys}
        out["summary"]["dev_max_all_layers"] = max(r.get("dev_max", 0) for r in recs)
    if wob:
        spread = {x: max(v) - min(v) for x, v in wob.items() if len(v) > 2}
        out["wobble_max"] = round(max(spread.values()), 4)
        out["wobble_mean"] = round(float(np.mean(list(spread.values()))), 4)
    s = json.dumps(out, indent=1)
    if a.out:
        open(a.out, "w").write(s)
    print(json.dumps({k: out.get(k) for k in ("cfg", "summary", "wobble_max", "wobble_mean")}))


if __name__ == "__main__":
    main()
