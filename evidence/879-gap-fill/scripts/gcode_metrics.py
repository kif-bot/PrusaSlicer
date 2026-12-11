#!/usr/bin/env python3
"""Per-layer metrics of perimeter G-code for the E19 (Arachne) triage.

The parser handles G1 and G2/G3 (I/J arcs, split into chords for geometry, but
counted as one move), absolute and relative E, G92 E, ;TYPE: and ;LAYER_CHANGE.
The width of each extruding move is derived from the extruded volume:
spacing = E * filament_area / (length * layer_height), i.e. the width of a
rectangle of the same cross-section. Beads drawn with that width touch their
neighbours exactly, so painted overlap means double extrusion and unpainted
area inside the layer outline means a gap.

Usage:
  python3 -B gcode_metrics.py <file.gcode> <model.json> [--layers z1,z2|mid|all]
                              [--px 0.02] [--out metrics.json]
Prints a JSON document with one record per analysed layer.
"""
import argparse
import os
import json
import math
import re
import sys
from collections import defaultdict

import numpy as np
from scipy import ndimage
import shapely
from shapely import wkt as shp_wkt

PERIM_ROLES = {"Perimeter", "External perimeter", "Overhang perimeter"}
SKIP_ROLES = {"Skirt", "Skirt/Brim", "Brim", "Wipe tower", "Custom", "Support material",
              "Support material interface", ""}

num = re.compile(r"([A-Z])([-+]?\d*\.?\d+(?:[eE][-+]?\d+)?)")


def parse(path):
    """Return config dict and a list of layers, each {z, h, moves:[...]}."""
    cfg = {}
    layers = []
    cur = None
    x = y = z = e = 0.0
    rel_e = False
    role = ""
    run_id = 0
    last_extruding = False
    pending_z = None
    with open(path, "r", errors="replace") as f:
        lines = f.readlines()
    for raw in lines:
        line = raw.strip()
        if line.startswith(";"):
            c = line[1:].strip()
            if c.startswith("TYPE:"):
                role = c[5:].strip()
            elif c == "LAYER_CHANGE":
                cur = {"z": None, "h": None, "moves": []}
                layers.append(cur)
            elif c.startswith("Z:") and cur is not None and cur["z"] is None:
                cur["z"] = float(c[2:])
            elif c.startswith("HEIGHT:") and cur is not None and cur["h"] is None:
                try:
                    cur["h"] = float(c[7:])
                except ValueError:
                    pass
            elif " = " in c:
                k, v = c.split(" = ", 1)
                cfg[k.strip()] = v.strip()
            continue
        code = line.split(";", 1)[0].strip()
        if not code:
            continue
        cmd = code.split()[0]
        if cmd == "M83":
            rel_e = True
            continue
        if cmd == "M82":
            rel_e = False
            continue
        if cmd == "G92":
            for k, v in num.findall(code[3:]):
                if k == "E":
                    e = float(v)
            continue
        if cmd not in ("G0", "G1", "G2", "G3"):
            continue
        p = {k: float(v) for k, v in num.findall(code[len(cmd):])}
        nx, ny, nz = p.get("X", x), p.get("Y", y), p.get("Z", z)
        de = 0.0
        if "E" in p:
            de = p["E"] if rel_e else p["E"] - e
            e = e + p["E"] if rel_e else p["E"]
        xy_move = (nx != x or ny != y)
        if de > 0 and xy_move and cur is not None and role not in SKIP_ROLES:
            if not last_extruding:
                run_id += 1
            if cmd in ("G2", "G3"):
                pts = arc_points(x, y, nx, ny, p.get("I", 0.0), p.get("J", 0.0), cmd == "G2")
            else:
                pts = [(x, y), (nx, ny)]
            cur["moves"].append({"role": role, "pts": pts, "de": de, "run": run_id, "cmd": cmd})
            last_extruding = True
        elif xy_move or de < 0:
            last_extruding = False
        x, y, z = nx, ny, nz
    return cfg, [l for l in layers if l["z"] is not None]


def arc_points(x0, y0, x1, y1, i, j, cw, max_seg=0.05):
    cx, cy = x0 + i, y0 + j
    r = math.hypot(i, j)
    a0 = math.atan2(y0 - cy, x0 - cx)
    a1 = math.atan2(y1 - cy, x1 - cx)
    if cw:
        while a1 >= a0:
            a1 -= 2 * math.pi
    else:
        while a1 <= a0:
            a1 += 2 * math.pi
    n = max(2, int(abs(a1 - a0) * r / max_seg) + 1)
    pts = [(cx + r * math.cos(a0 + (a1 - a0) * k / n), cy + r * math.sin(a0 + (a1 - a0) * k / n)) for k in range(n)]
    pts.append((x1, y1))
    return pts


def polyline_len(pts):
    return sum(math.dist(pts[k], pts[k + 1]) for k in range(len(pts) - 1))


def cfg_float(cfg, key, default):
    v = cfg.get(key)
    if v is None:
        return default
    try:
        return float(v.split(",")[0].rstrip("%"))
    except ValueError:
        return default


def bead_widths(layer, fil_area, h):
    for m in layer["moves"]:
        ln = polyline_len(m["pts"])
        m["len"] = ln
        m["w"] = m["de"] * fil_area / (ln * h) if ln > 1e-6 else 0.0


def paint(moves, origin, shape, px):
    """Return (count, cover): count = number of distinct runs covering a pixel."""
    count = np.zeros(shape, np.int16)
    by_run = defaultdict(list)
    for m in moves:
        by_run[m["run"]].append(m)
    ox, oy = origin
    for run, ms in by_run.items():
        segs = []
        for m in ms:
            for k in range(len(m["pts"]) - 1):
                segs.append((*m["pts"][k], *m["pts"][k + 1], m["w"] / 2))
        segs = np.array(segs)
        if len(segs) == 0:
            continue
        r = segs[:, 4].max()
        x0 = int(math.floor((min(segs[:, 0].min(), segs[:, 2].min()) - r - ox) / px)) - 1
        x1 = int(math.ceil((max(segs[:, 0].max(), segs[:, 2].max()) + r - ox) / px)) + 1
        y0 = int(math.floor((min(segs[:, 1].min(), segs[:, 3].min()) - r - oy) / px)) - 1
        y1 = int(math.ceil((max(segs[:, 1].max(), segs[:, 3].max()) + r - oy) / px)) + 1
        x0, y0 = max(x0, 0), max(y0, 0)
        x1, y1 = min(x1, shape[1]), min(y1, shape[0])
        if x1 <= x0 or y1 <= y0:
            continue
        mask = np.zeros((y1 - y0, x1 - x0), bool)
        for ax, ay, bx, by, hw in segs:
            sx0 = max(int((min(ax, bx) - hw - ox) / px) - x0 - 1, 0)
            sx1 = min(int((max(ax, bx) + hw - ox) / px) - x0 + 2, mask.shape[1])
            sy0 = max(int((min(ay, by) - hw - oy) / px) - y0 - 1, 0)
            sy1 = min(int((max(ay, by) + hw - oy) / px) - y0 + 2, mask.shape[0])
            if sx1 <= sx0 or sy1 <= sy0:
                continue
            gx = ox + (np.arange(sx0, sx1) + x0 + 0.5) * px
            gy = oy + (np.arange(sy0, sy1) + y0 + 0.5) * px
            X, Y = np.meshgrid(gx, gy)
            dx, dy = bx - ax, by - ay
            l2 = dx * dx + dy * dy
            t = np.clip(((X - ax) * dx + (Y - ay) * dy) / l2, 0, 1) if l2 > 0 else 0
            d2 = (X - ax - t * dx) ** 2 + (Y - ay - t * dy) ** 2
            mask[sy0:sy1, sx0:sx1] |= d2 <= hw * hw
        count[y0:y1, x0:x1] += mask
    return count


def blobs(mask, px, min_area):
    lab, n = ndimage.label(mask)
    if n == 0:
        return 0, 0.0, 0.0
    areas = ndimage.sum(mask, lab, index=np.arange(1, n + 1)) * px * px
    big = areas[areas >= min_area]
    return int(len(big)), float(big.sum()), float(big.max() if len(big) else 0.0)


def analyse(gcode, model, layers_sel, px):
    cfg, layers = parse(gcode)
    fil_d = cfg_float(cfg, "filament_diameter", 1.75)
    fil_area = math.pi * fil_d * fil_d / 4
    lh = cfg_float(cfg, "layer_height", 0.2)
    meta = json.load(open(model))
    section = shp_wkt.loads(meta["section_wkt"])
    ext_w = None
    zs = [l["z"] for l in layers]
    if layers_sel in ("all", "allz"):
        pick = list(range(len(layers)))
    elif layers_sel == "mid":
        target = meta["height"] / 2
        pick = [int(np.argmin([abs(z - target) for z in zs]))]
    else:
        pick = []
        for t in layers_sel.split(","):
            pick.append(int(np.argmin([abs(z - float(t)) for z in zs])))
    out = []
    prev_cover = None
    for li, layer in enumerate(layers):
        h = layer["h"] or (layer["z"] - (layers[li - 1]["z"] if li else 0.0)) or lh
        bead_widths(layer, fil_area, h)
        need_prev = layers_sel == "all"
        if li not in pick and not need_prev:
            continue
        moves = [m for m in layer["moves"] if m["len"] > 0]
        if not moves:
            continue
        rec = {"layer": li, "z": layer["z"], "h": h}
        roles = defaultdict(lambda: {"moves": 0, "arcs": 0, "len": 0.0, "runs": set()})
        for m in moves:
            r = roles[m["role"]]
            r["moves"] += 1
            r["arcs"] += m["cmd"] in ("G2", "G3")
            r["len"] += m["len"]
            r["runs"].add(m["run"])
        rec["roles"] = {k: {"moves": v["moves"], "arcs": v["arcs"], "len": round(v["len"], 3), "runs": len(v["runs"])}
                        for k, v in roles.items()}
        # runs: continuous extrusions between travels
        runs = defaultdict(lambda: {"len": 0.0, "roles": set(), "moves": []})
        for m in moves:
            runs[m["run"]]["len"] += m["len"]
            runs[m["run"]]["roles"].add(m["role"])
            runs[m["run"]]["moves"].append(m)
        rec["runs_total"] = len(runs)
        tiny = [r for r in runs.values() if r["len"] < 1.0]
        rec["tiny_runs_lt1mm"] = len(tiny)
        rec["tiny_runs_lt1mm_roles"] = sorted({ro for r in tiny for ro in r["roles"]})
        # order of tiny runs: how many are printed before the first perimeter loop longer than 5 mm
        first_long = next((i for i, (k, r) in enumerate(runs.items()) if r["len"] >= 5.0), None)
        rec["tiny_runs_before_first_long"] = sum(1 for i, (k, r) in enumerate(runs.items())
                                                 if r["len"] < 1.0 and first_long is not None and i < first_long)
        # tiny runs printed before the perimeter run they touch (dots printed first and overprinted later)
        run_list = list(runs.items())
        order = {k: i for i, (k, r) in enumerate(run_list)}
        before = 0
        for k, r in run_list:
            if r["len"] >= 1.0:
                continue
            p = np.array(r["moves"][0]["pts"][0])
            for k2, r2 in run_list:
                if r2["len"] < 5.0 or not (r2["roles"] & PERIM_ROLES):
                    continue
                pts = np.array([q for m in r2["moves"] for q in m["pts"]])
                if np.min(np.linalg.norm(pts - p, axis=1)) < 0.8 and order[k] < order[k2]:
                    before += 1
                    break
        rec["tiny_runs_before_touching_perimeter"] = before
        rec["tiny_runs_lens"] = sorted(round(r["len"], 2) for r in runs.values() if r["len"] < 1.0)[:40]
        # fold-back: a run that turns by ~180 deg and goes back over itself (the same bead printed twice)
        fold = []
        for r in runs.values():
            segs = []
            for m in r["moves"]:
                for k in range(len(m["pts"]) - 1):
                    a_, b_ = np.array(m["pts"][k]), np.array(m["pts"][k + 1])
                    if np.linalg.norm(b_ - a_) > 1e-4:
                        segs.append((a_, b_))
            for (a1, b1), (a2, b2) in zip(segs, segs[1:]):
                d1, d2 = b1 - a1, b2 - a2
                c = float(np.dot(d1, d2) / (np.linalg.norm(d1) * np.linalg.norm(d2)))
                if c < -0.98:
                    fold.append(min(np.linalg.norm(d1), np.linalg.norm(d2)))
        rec["foldback_count"] = sum(1 for f in fold if f > 0.5)
        rec["foldback_max_mm"] = round(max(fold), 3) if fold else 0.0
        # seam closure of external perimeter runs: distance between end and start of the run
        closures = []
        for r in runs.values():
            if r["roles"] <= {"External perimeter", "Overhang perimeter"} and r["len"] > 5.0:
                a = r["moves"][0]["pts"][0]
                b = r["moves"][-1]["pts"][-1]
                closures.append(math.dist(a, b))
        rec["ext_loop_closure"] = sorted(round(c, 3) for c in closures)
        perims = [m for m in moves if m["role"] in PERIM_ROLES]
        ws = [m["w"] for m in perims]
        if ws:
            rec["perim_w_min"], rec["perim_w_max"] = round(min(ws), 3), round(max(ws), 3)
        # alignment of the model section with the printed layer (bbox centres)
        allpts = np.array([p for m in moves for p in m["pts"]])
        bx0, by0 = allpts.min(0)
        bx1, by1 = allpts.max(0)
        sx0, sy0, sx1, sy1 = section.bounds
        dx = (bx0 + bx1) / 2 - (sx0 + sx1) / 2
        dy = (by0 + by1) / 2 - (sy0 + sy1) / 2
        sec = shapely.affinity.translate(section, dx, dy)
        origin = (bx0 - 1.0, by0 - 1.0)
        shape = (int((by1 - by0 + 2.0) / px) + 1, int((bx1 - bx0 + 2.0) / px) + 1)
        count = paint(moves, origin, shape, px)
        cover = count > 0
        if li in pick:
            gx = origin[0] + (np.arange(shape[1]) + 0.5) * px
            gy = origin[1] + (np.arange(shape[0]) + 0.5) * px
            X, Y = np.meshgrid(gx, gy)
            # region the beads should fill: outline minus (width - spacing)/2 of the external perimeter
            ew = cfg_float(cfg, "external_perimeter_extrusion_width", 0.45)
            if "nozzle_diameter" in cfg and ew == 0:
                ew = 1.125 * cfg_float(cfg, "nozzle_diameter", 0.4)
            inset = 0.5 * h * (1 - math.pi / 4)
            target = shapely.contains_xy(sec.buffer(-inset - px), X, Y)
            gap = target & ~cover
            gap = ndimage.binary_opening(gap, iterations=1)
            ov = count >= 2
            ov = ndimage.binary_opening(ov, iterations=1)
            rec["target_mm2"] = round(float(target.sum()) * px * px, 3)
            n, a, mx = blobs(gap, px, 0.01)
            rec["gap_blobs"], rec["gap_mm2"], rec["gap_max_mm2"] = n, round(a, 4), round(mx, 4)
            n, a, mx = blobs(ov, px, 0.01)
            rec["overlap_blobs"], rec["overlap_mm2"], rec["overlap_max_mm2"] = n, round(a, 4), round(mx, 4)
            # overlap among perimeter/gap-fill beads only (infill/perimeter overlap is intentional: infill_overlap)
            pcount = paint([m for m in moves if m["role"] in PERIM_ROLES or m["role"] == "Gap fill"], origin, shape, px)
            pov = ndimage.binary_opening(pcount >= 2, iterations=1)
            n, a, mx = blobs(pov, px, 0.01)
            rec["perim_overlap_blobs"], rec["perim_overlap_mm2"], rec["perim_overlap_max_mm2"] = n, round(a, 4), round(mx, 4)
            # longest overlap blob extent (a bead printed twice gives a long blob)
            lab, nl = ndimage.label(pov)
            ext_max = 0.0
            for sl in ndimage.find_objects(lab):
                if sl is not None:
                    ext_max = max(ext_max, math.hypot(sl[0].stop - sl[0].start, sl[1].stop - sl[1].start) * px)
            rec["perim_overlap_longest_mm"] = round(ext_max, 3)
            if os.environ.get("E19_PLOT"):
                np.savez_compressed(os.environ["E19_PLOT"] + f"_z{layer['z']:.2f}.npz", count=count, pcount=pcount,
                                    target=target, gap=gap, origin=np.array(origin), px=px)
            outside = cover & ~shapely.contains_xy(sec.buffer(0.05), X, Y)
            rec["outside_mm2"] = round(float(ndimage.binary_opening(outside).sum()) * px * px, 4)
            # unsupported: bead centreline samples farther than w/2 from anything of the previous layer
            if prev_cover is not None and li > 0:
                pc, porg, pshape = prev_cover
                prev = np.zeros(shape, bool)
                ox = int(round((porg[0] - origin[0]) / px))
                oy = int(round((porg[1] - origin[1]) / px))
                ys0, xs0 = max(oy, 0), max(ox, 0)
                ys1, xs1 = min(oy + pshape[0], shape[0]), min(ox + pshape[1], shape[1])
                if ys1 > ys0 and xs1 > xs0:
                    prev[ys0:ys1, xs0:xs1] = pc[ys0 - oy:ys1 - oy, xs0 - ox:xs1 - ox]
                dist = ndimage.distance_transform_edt(~prev) * px
                air = defaultdict(float)
                for m in moves:
                    for k in range(len(m["pts"]) - 1):
                        a_, b_ = np.array(m["pts"][k]), np.array(m["pts"][k + 1])
                        L = np.linalg.norm(b_ - a_)
                        ns = max(1, int(L / 0.05))
                        for s in range(ns):
                            p = a_ + (b_ - a_) * (s + 0.5) / ns
                            ix = int((p[0] - origin[0]) / px)
                            iy = int((p[1] - origin[1]) / px)
                            if 0 <= iy < shape[0] and 0 <= ix < shape[1] and dist[iy, ix] > m["w"] / 2:
                                air[m["role"]] += L / ns
                rec["in_air_len"] = {k: round(v, 3) for k, v in air.items() if v > 0.01}
            out.append(rec)
        prev_cover = (cover, origin, shape)
    return {"gcode_cfg": {k: cfg.get(k) for k in ("perimeter_generator", "gcode_resolution", "arc_fitting",
                                                  "layer_height", "perimeters", "nozzle_diameter",
                                                  "external_perimeter_extrusion_width", "perimeter_extrusion_width",
                                                  "fill_density", "resolution")},
            "layers_total": len(layers), "records": out}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("gcode")
    ap.add_argument("model")
    ap.add_argument("--layers", default="mid")
    ap.add_argument("--px", type=float, default=0.02)
    ap.add_argument("--out")
    a = ap.parse_args()
    res = analyse(a.gcode, a.model, a.layers, a.px)
    s = json.dumps(res, indent=1)
    if a.out:
        open(a.out, "w").write(s)
    else:
        print(s)


if __name__ == "__main__":
    main()
