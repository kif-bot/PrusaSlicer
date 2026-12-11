#!/usr/bin/env python3
"""Evidence plots for the E19 triage (generated models only).

Usage: python3 -B plots.py <dir with 3.0 *.gcode> <models dir> <res30.json> <png out dir> [<dir with 2.9.7 *.gcode> <res297.json>]
"""
import json
import math
import sys
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
import numpy as np

from gcode_metrics import parse, bead_widths, cfg_float

ROLE_COLOR = {"External perimeter": "#e07b00", "Perimeter": "#f2c200", "Overhang perimeter": "#3060d0",
              "Gap fill": "#ffffff", "Solid infill": "#9b3cc4", "Internal infill": "#a02020",
              "Top solid infill": "#e03030", "Bridge infill": "#4080c0"}


def layer_at(gcode, z):
    cfg, layers = parse(gcode)
    li = int(np.argmin([abs(l["z"] - z) for l in layers]))
    fil = math.pi * cfg_float(cfg, "filament_diameter", 1.75) ** 2 / 4
    bead_widths(layers[li], fil, layers[li]["h"] or 0.2)
    return layers[li]


def draw(ax, layer, xlim=None, ylim=None, label_tiny=False, title=""):
    ax.set_facecolor("#303030")
    # scale line widths: data units -> points
    fig = ax.figure
    for m in layer["moves"]:
        if m["len"] <= 0:
            continue
        pts = np.array(m["pts"])
        ax.plot(pts[:, 0], pts[:, 1], color=ROLE_COLOR.get(m["role"], "#888888"), lw=0.8, solid_capstyle="round")
    if label_tiny:
        runs = {}
        for i, m in enumerate(layer["moves"]):
            runs.setdefault(m["run"], []).append(m)
        order = {k: i for i, k in enumerate(runs)}
        for k, ms in runs.items():
            ln = sum(m["len"] for m in ms)
            if ln < 1.0 and ms[0]["role"] != "Gap fill":
                p = ms[0]["pts"][0]
                ax.plot([p[0]], [p[1]], "o", ms=7, mfc="none", mec="#00ff60", mew=1.5)
    if xlim:
        ax.set_xlim(*xlim)
    if ylim:
        ax.set_ylim(*ylim)
    ax.set_aspect("equal")
    ax.set_title(title, fontsize=9)
    ax.tick_params(labelsize=7)


def coverage_png(npz, out, title, xlim=None, ylim=None):
    d = np.load(npz)
    count, pcount, target, gap = d["count"], d["pcount"], d["target"], d["gap"]
    ox, oy = d["origin"]
    px = float(d["px"])
    img = np.zeros(count.shape + (3,))
    img[target] = (0.25, 0.25, 0.25)
    img[count >= 1] = (0.85, 0.75, 0.35)
    img[pcount >= 2] = (0.2, 0.45, 1.0)
    img[gap] = (1.0, 0.1, 0.1)
    ext = (ox, ox + count.shape[1] * px, oy, oy + count.shape[0] * px)
    fig, ax = plt.subplots(figsize=(7, 7))
    ax.imshow(img, origin="lower", extent=ext, interpolation="nearest")
    if xlim:
        ax.set_xlim(*xlim)
    if ylim:
        ax.set_ylim(*ylim)
    ax.set_title(title + "\nred = gap inside the outline, blue = two perimeter beads on the same spot", fontsize=9)
    fig.savefig(out, dpi=130, bbox_inches="tight")
    plt.close(fig)


def main():
    gdir, mdir, resf, outd = sys.argv[1:5]
    g297 = sys.argv[5] if len(sys.argv) > 5 else None
    res297 = json.load(open(sys.argv[6])) if len(sys.argv) > 6 else []
    outd = Path(outd)
    outd.mkdir(parents=True, exist_ok=True)
    res = json.load(open(resf))
    G = lambda n: str(Path(gdir) / f"{n}.gcode")

    # #174: ring, Classic vs Arachne (+2.9.7 if present)
    cols = [("3.0 Arachne", G("i174_ring2.89248_arachne")), ("3.0 Classic", G("i174_ring2.89248_classic"))]
    if g297:
        cols += [("2.9.7 Arachne", str(Path(g297) / "i174_ring2.89248_arachne.gcode")),
                 ("2.9.7 Classic", str(Path(g297) / "i174_ring2.89248_classic.gcode"))]
    fig, axs = plt.subplots(1, len(cols), figsize=(4.5 * len(cols), 4.8))
    for ax, (t, g) in zip(np.atleast_1d(axs), cols):
        l = layer_at(g, 2.4)
        c = np.array([p for m in l["moves"] for p in m["pts"]]).mean(0)
        draw(ax, l, (c[0] + 9, c[0] + 15.5), (c[1] - 3, c[1] + 3.5), title=f"{t}, ring wall 2.89248 mm, z=2.4")
    fig.suptitle("#174: ring with a wall of exactly 7 lines, 4 perimeters (white = gap fill)", fontsize=10)
    fig.savefig(outd / "i174_ring.png", dpi=130, bbox_inches="tight")
    plt.close(fig)

    # #177: tiny Arachne dots (green circles) on the necks plate and the bulge box
    for case, z, title in (("i179_necks", 1.5, "necks plate, 0.10 mm layers"), ("i177_bulgebox", 0.2, "bulge box, first layer")):
        fig, axs = plt.subplots(1, 2, figsize=(13, 5.5))
        for ax, gen in zip(axs, ("arachne", "classic")):
            l = layer_at(G(f"{case}_{gen}"), z)
            draw(ax, l, label_tiny=True, title=f"3.0 {gen}: {title}, z={l['z']}")
        fig.suptitle("#177: green circles = extrusions shorter than 1 mm (not gap fill)", fontsize=10)
        fig.savefig(outd / f"i177_{case}.png", dpi=130, bbox_inches="tight")
        plt.close(fig)

    # #178: distance of the external perimeter from the ideal offset of the shallow arc (z=2.0)
    from shapely import wkt, affinity
    from shapely.geometry import Point
    meta = json.load(open(Path(mdir) / "longcurve.json"))
    bx = meta["bbox"]
    sec = affinity.translate(wkt.loads(meta["section_wkt"]), 125 - (bx[0] + bx[2]) / 2, 105 - (bx[1] + bx[3]) / 2)
    ideal = sec.buffer(-0.225).exterior
    fig, ax = plt.subplots(figsize=(10, 4))
    for gen, col in (("arachne", "#d05000"), ("classic", "#2060c0")):
        l = layer_at(G(f"i178_longcurve_{gen}"), 2.0)
        V = sorted(set((q[0], q[1]) for m in l["moves"] if m["role"] == "External perimeter"
                       for q in m["pts"] if abs(q[0] - 125) < 72 and q[1] > 105))
        xs, ds = [], []
        for p0, p1 in zip(V[:-1], V[1:]):
            for t in np.linspace(0, 1, 41):
                q = (p0[0] + (p1[0] - p0[0]) * t, p0[1] + (p1[1] - p0[1]) * t)
                xs.append(q[0] - 125)
                ds.append(ideal.distance(Point(*q)) * 1000)
        ax.plot(xs, ds, color=col, lw=1, label=f"3.0 {gen}: {len(V)} vertices, max {max(ds):.1f} um")
        ax.plot([v[0] - 125 for v in V], [ideal.distance(Point(*v)) * 1000 for v in V], "o", color=col, ms=3)
    ax.axhline(12.5, color="k", lw=0.6, ls="--", label="gcode_resolution 0.0125 mm")
    ax.set_xlabel("x [mm]")
    ax.set_ylabel("distance from ideal centre line [um]")
    ax.legend(fontsize=8)
    ax.set_title("#178: 150 mm bar, arc side R=1875 mm, z=2.0. Arachne chords up to 17 mm: "
                 "removeColinearEdges(0.005 rad) drops vertices by angle only", fontsize=9)
    fig.savefig(outd / "i178_arc_deviation.png", dpi=130, bbox_inches="tight")
    plt.close(fig)

    # #182/#183: moves per layer vs gcode_resolution
    fig, axs = plt.subplots(1, 3, figsize=(14, 4))
    for ax, model in zip(axs, ("cyl", "gear", "lat")):
        for gen, st in (("arachne", "o-"), ("classic", "s--")):
            xs, ys = [], []
            for r in res:
                if r["arcdef"] or "fidelity" not in r or r["gen"] != gen:
                    continue
                if r["case"].startswith(("i182_" + model, "i183_" + model)):
                    xs.append(float(r["fidelity"]["cfg"]["gcode_resolution"]))
                    ys.append(r["fidelity"]["summary"]["perim_moves"])
            o = np.argsort(xs)
            ax.plot(np.array(xs)[o], np.array(ys)[o], st, label=f"3.0 {gen}")
            for r in res297:
                pass
        ax.set_xscale("log")
        ax.set_xticks([0.0125, 0.0625, 0.125], ["0.0125", "0.0625", "0.125"])
        ax.minorticks_off()
        ax.set_xlabel("gcode_resolution [mm]")
        ax.set_ylabel("perimeter G1 moves per layer")
        ax.set_title({"cyl": "cylinder D40, 2048 facets", "gear": "fine gear", "lat": "triangle lattice"}[model], fontsize=9)
        ax.legend(fontsize=8)
    fig.suptitle("#182/#183: perimeter moves vs G-code resolution (arc fitting disabled)", fontsize=10)
    fig.savefig(outd / "i183_moves.png", dpi=130, bbox_inches="tight")
    plt.close(fig)


if __name__ == "__main__":
    main()
