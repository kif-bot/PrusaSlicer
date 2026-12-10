#!/usr/bin/env python3
"""usage: vaselayers.py <gcode>...
For each G-code: the spiral vase layers (the layers with an extrusion that also raises Z and no
extrusion role other than the external perimeter: a solid layer may raise Z while it extrudes), the
retractions (G10, or G1 with only a negative E) in the first vase layer, which holds the layer
change from the solid bottom, and in the other vase layers. The retraction at the end of the print
is left out."""
import re, sys
for path in sys.argv[1:]:
    layer, vase, solid, events = 0, set(), set(), []
    for raw in open(path, errors='replace'):
        if raw.startswith(';LAYER_CHANGE'):
            layer += 1
        if raw.startswith(';TYPE:') and raw.strip() not in (';TYPE:External perimeter', ';TYPE:Custom'):
            solid.add(layer)
        line = raw.split(';', 1)[0].strip()
        if not line:
            continue
        if re.match(r'G1\b', line) and re.search(r'\bZ', line) and re.search(r'\bE[\d.]', line) \
                and re.search(r'\b[XY]', line):
            vase.add(layer)
        if line.startswith('G10') or re.fullmatch(r'G1 E-[\d.]+( F[\d.]+)?', line):
            events.append(layer)
    events = events[:-1]
    vase -= solid
    first = min(vase)
    print('%s layers=%d vase_layers=%d-%d (%d) retractions_first_vase_layer=%d retractions_other_vase_layers=%d'
          % (path.rsplit('/', 1)[-1], layer, first, max(vase), len(vase),
             sum(1 for l in events if l == first), sum(1 for l in events if l in vase and l != first)))
