#!/usr/bin/env python3
"""usage: wipes.py <gcode>...
For each G-code: the number of retractions (a run of retracting moves before the next extrusion),
how many of them move the nozzle while retracting (wipe), and the travel moves."""
import re, sys

word = re.compile(r'([XYZEF])(-?[0-9.]+)')
for path in sys.argv[1:]:
    relative = False
    x = y = e = 0.
    retractions = wipes = travels = 0
    in_retraction = wiped = False
    for line in open(path, errors='replace'):
        line = line.split(';', 1)[0].strip()
        if not line:
            continue
        cmd = line.split()[0]
        if cmd == 'M83': relative = True; continue
        if cmd == 'M82': relative = False; continue
        if cmd == 'G92':
            for k, v in word.findall(line):
                if k == 'E': e = float(v)
            continue
        if cmd not in ('G0', 'G1', 'G2', 'G3'):
            continue
        w = dict(word.findall(line))
        nx, ny = float(w.get('X', x)), float(w.get('Y', y))
        moves_xy = (nx, ny) != (x, y) or cmd in ('G2', 'G3')
        de = 0.
        if 'E' in w:
            de = float(w['E']) if relative else float(w['E']) - e
            e = e + de if relative else float(w['E'])
        if de < 0:
            in_retraction = True
            wiped = wiped or moves_xy
        elif de > 0:
            if in_retraction:
                retractions += 1
                wipes += wiped
            in_retraction = wiped = False
        elif moves_xy:
            travels += 1
        x, y = nx, ny
    print(f'{path.rsplit("/", 1)[-1]} retractions={retractions} wiped={wipes} without_wipe={retractions - wipes} travels={travels}')
