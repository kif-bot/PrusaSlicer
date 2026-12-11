#!/usr/bin/env python3
"""#879: extrusion length per role over all layers, and gap-fill runs, for the Classic output before and after
the fix and for 2.9.7, on the cases sliced with the same settings in all three.

Usage: python3 -B compare_297.py <before dir> <after dir> <2.9.7 dir> <out.md>
"""
import sys
from pathlib import Path

from compare_879 import role_totals

# This corpus case -> the triage case sliced by 2.9.7 with the same model and settings.
PAIRS = [("c879_walls_r0_full", "i175_walls_r0"), ("c879_wedge", "i177_wedge"), ("c879_lattice", "i177_trilattice")]


def main():
    before, after, v297, out_md = sys.argv[1:5]
    md = []
    for case, case297 in PAIRS:
        rb, gb = role_totals(Path(before) / f"{case}_classic.gcode")
        ra, ga = role_totals(Path(after) / f"{case}_classic.gcode")
        r7, g7 = role_totals(Path(v297) / f"{case297}_classic.gcode")
        md += [f"## `{case}` (2.9.7: `{case297}`)", "", f"Gap-fill runs: before {gb}, after {ga}, 2.9.7 {g7}.", "",
               "| role | before mm | after mm | 2.9.7 mm |", "|---|---|---|---|"]
        for role in sorted(set(rb) | set(ra) | set(r7)):
            md.append(f"| {role} | {rb.get(role, 0.0)} | {ra.get(role, 0.0)} | {r7.get(role, 0.0)} |")
        md.append("")
    Path(out_md).write_text("\n".join(md))
    print("\n".join(md))


if __name__ == "__main__":
    main()
