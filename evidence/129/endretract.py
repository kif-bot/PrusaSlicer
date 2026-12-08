#!/usr/bin/env python3
"""usage: endretract.py <gcode>...
For each G-code: the tool active at the end of the print, the length each tool is retracted by and
the E position where the custom end G-code starts. The slicer starts it with the tag
";TYPE:Custom" after the end retraction; the last such tag of the file is taken."""
import re, sys

word = re.compile(r'([XYZEF])(-?[0-9.]+)')
for path in sys.argv[1:]:
    lines = open(path, errors='replace').read().splitlines()
    ends = [i for i, l in enumerate(lines) if l.startswith(';TYPE:Custom')]
    if not ends:
        sys.exit(f'{path}: no ;TYPE:Custom tag')
    relative = False
    e = 0.
    tool = 0
    retracted = {}
    for raw in lines[:ends[-1]]:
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
        if cmd in ('G10', 'G11'):
            sys.exit(f'{path}: firmware retraction is not supported')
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
    mode = 'relative E' if relative else f'absolute E at {e:.5f}'
    print(f'{path.rsplit("/", 1)[-1]} last_tool=T{tool} retracted: {state} ({mode})')
