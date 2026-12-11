#!/usr/bin/env python3
"""Retracts (G1 E- without XY) per layer: layer_z count."""
import re, sys
z = 0.0; c = {}
for l in open(sys.argv[1]):
    if l.startswith(';Z:'):
        z = l[3:].strip(); continue
    code = l.split(';')[0]
    if code.startswith('G1') and re.search(r'\sE-', code) and not re.search(r'\s[XY]', code):
        c[z] = c.get(z, 0) + 1
for k in c:
    print(k, c[k])
