#!/usr/bin/env python3
"""usage: endretract.py <gcode>...
For each G-code: the length each tool is retracted by at the end of the print, before the end
G-code of the filaments and the printer: the first "; Filament-specific end gcode" which no tool
select follows (at a tool change, the end G-code of the filament comes before the tool select)."""
import re, sys

word = re.compile(r'([XYZEF])(-?[0-9.]+)')
for path in sys.argv[1:]:
    relative = False
    e = 0.
    tool = 0
    retracted = {}
    lines = open(path, errors='replace').read().splitlines()
    for i, raw in enumerate(lines):
        if raw.startswith('; Filament-specific end gcode') and not any(
                re.match(r'T\d+\b', l) for l in lines[i + 1:i + 4]):
            break
        line = raw.split(';', 1)[0].strip()
        if not line:
            continue
        cmd = line.split()[0]
        if cmd == 'M83': relative = True; continue
        if cmd == 'M82': relative = False; continue
        if re.fullmatch(r'T\d+', cmd): tool = int(cmd[1:]); continue
        if cmd == 'G92':
            for k, v in word.findall(line):
                if k == 'E': e = float(v)
            continue
        if cmd not in ('G0', 'G1', 'G2', 'G3'):
            continue
        w = dict(word.findall(line))
        if 'E' not in w:
            continue
        de = float(w['E']) if relative else float(w['E']) - e
        e = e + de if relative else float(w['E'])
        r = retracted.get(tool, 0.)
        retracted[tool] = r - de if de < 0 else max(0., r - de)
    state = ' '.join(f'T{t}={r:.3f}' for t, r in sorted(retracted.items()))
    print(f'{path.rsplit("/", 1)[-1]} last_tool=T{tool} retracted: {state}')
