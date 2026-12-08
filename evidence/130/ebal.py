#!/usr/bin/env python3
"""usage: ebal.py <gcode>...; per tool, sums the retractions (moves with a negative E) and the
de-retractions (G1 with a positive E and no X, Y or Z) of a G-code in relative E mode."""
import re, sys
W = re.compile(r'^G[0-3]\b')
for path in sys.argv[1:]:
    tool, stats = 0, {}
    for line in open(path, errors='replace'):
        line = line.split(';', 1)[0].strip()
        if re.match(r'^T(\d+)\b', line):
            tool = int(re.match(r'^T(\d+)', line).group(1)); continue
        if not W.match(line): continue
        e = re.search(r'\bE(-?[\d.]+)', line)
        if not e: continue
        e = float(e.group(1)); s = stats.setdefault(tool, [0., 0., 0])
        if e < 0: s[0] -= e
        elif not re.search(r'\b[XYZ]-?[\d.]', line): s[1] += e; s[2] += 1
    print(path.split('/')[-1] + ': ' + ', '.join(
        'T%d retracted %.4f de-retracted %.4f (%d) net %+.4f' % (t, r, d, n, d - r)
        for t, (r, d, n) in sorted(stats.items())))
