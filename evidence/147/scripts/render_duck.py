# Render one layer of G-code files side by side, the layer below in grey, top solid infill in red.
# usage: render_duck.py <z> <x0> <x1> <y0> <y1> <out.png> <label>=<file.gcode> ...
import sys, re
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection

def layers(path):
    out = {}; z = None; role = ""; x = y = 0.0; w = 0.45
    for ln in open(path):
        if ln.startswith(";Z:"): z = round(float(ln[3:]), 2); continue
        if ln.startswith(";TYPE:"): role = ln[6:].strip(); continue
        if ln.startswith(";WIDTH:"): w = float(ln[7:]); continue
        if not ln.startswith(("G1 ", "G0 ")): continue
        d = dict((k, float(v)) for k, v in re.findall(r"([XYE])(-?[\d.]+)", ln.split(";")[0]))
        nx, ny = d.get("X", x), d.get("Y", y)
        if d.get("E", 0) > 0 and z is not None and (nx, ny) != (x, y):
            out.setdefault(z, []).append(((x, y), (nx, ny), role, w))
        x, y = nx, ny
    return out

z = round(float(sys.argv[1]), 2)
x0, x1, y0, y1 = map(float, sys.argv[2:6])
inputs = [a.split("=", 1) for a in sys.argv[7:]]
fig, axes = plt.subplots(1, len(inputs), figsize=(5.5 * len(inputs), 5.6))
for ax, (label, path) in zip(axes, inputs):
    L = layers(path)
    zs = sorted(L); zb = zs[zs.index(z) - 1]
    pts_per_mm = 5.6 * 0.8 * 72 / (y1 - y0)
    def draw(segs, color_of, alpha, zorder):
        segs = [s for s in segs if min(s[0][0], s[1][0]) < x1 and max(s[0][0], s[1][0]) > x0 and min(s[0][1], s[1][1]) < y1 and max(s[0][1], s[1][1]) > y0]
        if segs:
            ax.add_collection(LineCollection([(a, b) for a, b, _, _ in segs], colors=[color_of(r) for _, _, r, _ in segs],
                linewidths=[0.5 * w * pts_per_mm for *_, w in segs], alpha=alpha, capstyle="round", zorder=zorder))
        return segs
    draw(L[zb], lambda r: "0.6", 1.0, 1)
    segs = draw(L[z], lambda r: "red" if r == "Top solid infill" else "tab:blue", 0.75, 2)
    top = sum(((a[0]-b[0])**2 + (a[1]-b[1])**2) ** 0.5 for a, b, r, _ in L[z] if r == "Top solid infill"
              and x0 < a[0] < x1 and y0 < a[1] < y1)
    ax.set_xlim(x0, x1); ax.set_ylim(y0, y1); ax.set_aspect("equal")
    ax.set_title(f"{label}: z {z} (grey: z {zb})\ntop solid infill in view {top:.2f} mm", fontsize=10)
    ax.set_xlabel("x [mm]"); ax.set_ylabel("y [mm]")
fig.text(0.5, 0.01, "red: top solid infill, blue: other extrusions of the layer, grey: the layer below (lines drawn at half their width)", ha="center", fontsize=9)
fig.tight_layout(rect=(0, 0.04, 1, 0.97)); fig.savefig(sys.argv[6], dpi=110)
