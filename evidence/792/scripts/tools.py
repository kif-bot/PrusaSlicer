#!/usr/bin/env python3
"""Extruded filament length (mm, positive E of G1/G2/G3, relative E) per object label and tool."""
import re, sys
from collections import defaultdict
for path in sys.argv[1:]:
    tool, obj = None, None
    total = defaultdict(float)
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.split(";", 1)[0].strip()
        if not line:
            continue
        m = re.match(r"T(\d+)\b", line)
        if m:
            tool = int(m.group(1)); continue
        m = re.match(r"M486 S(-?\d+)", line)
        if m:
            obj = None if m.group(1) == "-1" else int(m.group(1)); continue
        if obj is not None and re.match(r"G[123]\b", line):
            m = re.search(r"\bE(-?[\d.]+)", line)
            if m and float(m.group(1)) > 0:
                total[(obj, tool)] += float(m.group(1))
    print(path.rsplit("/", 1)[-1])
    for obj in sorted({o for o, _ in total}):
        print(f"  object {obj}: " + ", ".join(f"T{t} {total[(o, t)]:.1f}" for (o, t) in sorted(total) if o == obj))
