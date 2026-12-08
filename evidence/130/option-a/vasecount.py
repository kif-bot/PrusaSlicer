#!/usr/bin/env python3
"""usage: vasecount.py <gcode>...
For each G-code: the layers, the retractions (G10, or G1 with only a negative E) in the spiral and
before it, and the layers of the spiral with a retraction. The spiral starts at the first
extrusion that also raises Z; the last retraction of the file, the end of the print, is left out."""
import re, sys
for path in sys.argv[1:]:
    layer, spiral, events = 0, False, []
    for raw in open(path, errors='replace'):
        if raw.startswith(';LAYER_CHANGE'):
            layer += 1
        line = raw.split(';', 1)[0].strip()
        if not line:
            continue
        if re.match(r'G1\b', line) and re.search(r'\bZ', line) and re.search(r'\bE[\d.]', line) \
                and re.search(r'\b[XY]', line):
            spiral = True
        if line.startswith('G10') or re.fullmatch(r'G1 E-[\d.]+( F[\d.]+)?', line):
            events.append((layer, spiral))
    events = events[:-1]
    in_spiral = [l for l, s in events if s]
    print('%s layers=%d retractions_before_spiral=%d retractions_in_spiral=%d spiral_layers_with_retraction=%d'
          % (path.rsplit('/', 1)[-1], layer, len(events) - len(in_spiral), len(in_spiral), len(set(in_spiral))))
