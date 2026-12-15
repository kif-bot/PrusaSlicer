#!/usr/bin/env python3
"""Plot the extrusion paths of one layer of several G-codes side by side.

Usage: plot_layer.py <z> <out.png> <title>=<gcode> ...
Walls (external perimeter, perimeter) are drawn thick by tool; infill thin and grey.
"""
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

from gpaths import parse  # noqa: E402

WALL_COLORS = {0: "#1f5fbf", 1: "#d9480f", 2: "#2b8a3e", 3: "#862e9c"}


def main():
    z = float(sys.argv[1])
    out = sys.argv[2]
    panels = [arg.split("=", 1) for arg in sys.argv[3:]]
    fig, axes = plt.subplots(1, len(panels), figsize=(6 * len(panels), 6.4), squeeze=False)
    for ax, (title, path) in zip(axes[0], panels):
        wall_length = 0.0
        for lz, tool, kind, x0, y0, x1, y1, _ in parse(path):
            if abs(lz - z) > 1e-6 or kind in ("Wipe tower", "Custom", "Skirt/Brim", "Skirt", "Brim"):
                continue
            if kind in ("External perimeter", "Perimeter"):
                ax.plot([x0, x1], [y0, y1], color=WALL_COLORS.get(tool, "black"),
                        linewidth=1.6 if kind == "External perimeter" else 1.0, solid_capstyle="round")
                wall_length += ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5
            else:
                ax.plot([x0, x1], [y0, y1], color="#adb5bd", linewidth=0.4)
        ax.set_title(f"{title}\nwalls {wall_length / 1000:.2f} m", fontsize=11)
        ax.set_aspect("equal")
        ax.set_xlabel("x [mm]")
        ax.set_ylabel("y [mm]")
    fig.suptitle(f"Layer z = {z} mm: walls by tool (blue T0, orange T1), infill grey", fontsize=12)
    fig.tight_layout()
    fig.savefig(out, dpi=110)


if __name__ == "__main__":
    main()
