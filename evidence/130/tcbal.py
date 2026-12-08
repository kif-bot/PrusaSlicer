#!/usr/bin/env python3
"""usage: tcbal.py <gcode>...; per tool, splits the de-retractions into the first one after a tool
select (tool change) and the others, and prints the retracted, de-retracted and net E."""
import re, sys
for path in sys.argv[1:]:
    tool, fresh, st = 0, False, {}
    for line in open(path, errors='replace'):
        line = line.split(';', 1)[0].strip()
        m = re.match(r'^T(\d+)\b', line)
        if m: tool, fresh = int(m.group(1)), True; continue
        if not re.match(r'^G[0-3]\b', line): continue
        e = re.search(r'\bE(-?[\d.]+)', line)
        if not e: continue
        e = float(e.group(1)); s = st.setdefault(tool, {'r': 0., 'tc': [0., 0], 'd': [0., 0]})
        if e < 0: s['r'] -= e
        elif not re.search(r'\b[XYZ]-?[\d.]', line):
            k = 'tc' if fresh else 'd'; s[k][0] += e; s[k][1] += 1; fresh = False
        else: fresh = False
    for t, s in sorted(st.items()):
        print('%s T%d: retracted %.4f, de-retracted after tool change %.4f (%d), other %.4f (%d), net %+.4f'
              % (path.split('/')[-1], t, s['r'], s['tc'][0], s['tc'][1], s['d'][0], s['d'][1], s['tc'][0] + s['d'][0] - s['r']))
