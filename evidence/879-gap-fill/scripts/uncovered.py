#!/usr/bin/env python3
"""#879: uncovered area of the walls plate on one layer (gcode_metrics.py: beads painted on a 0.02 mm raster,
the area inside the ideal outline that no bead covers), for several G-code files.

Usage: python3 -B uncovered.py <model .json> <z> <label=gcode> [<label=gcode> ...]
"""
import sys

from gcode_metrics import analyse


def main():
    model, z = sys.argv[1], sys.argv[2]
    print(f"Uncovered area on the layer at z = {z} ({model.rsplit('/', 1)[-1]}, 0.02 mm raster)\n")
    print("| G-code | uncovered mm² | holes | largest hole mm² |")
    print("|---|---|---|---|")
    for arg in sys.argv[3:]:
        label, path = arg.split("=", 1)
        rec = analyse(path, model, z, 0.02)["records"][0]
        print(f"| {label} | {rec['gap_mm2']:.3f} | {rec['gap_blobs']} | {rec['gap_max_mm2']:.4f} |")


if __name__ == "__main__":
    main()
