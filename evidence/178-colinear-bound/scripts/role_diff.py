#!/usr/bin/env python3
"""Moves per (layer, role) that differ between two G-code files (M73 progress lines are ignored).
Usage: python3 -B role_diff.py <before.gcode> <after.gcode>"""
import sys
from collections import defaultdict


def moves(path):
    out = defaultdict(list); z = role = None
    for line in open(path):
        if line.startswith(';Z:'):
            z = line[3:].strip()
        elif line.startswith(';TYPE:'):
            role = line[6:].strip()
        elif line.startswith(('G1', 'G2', 'G3', ';WIDTH')):
            out[(z, role)].append(line.strip())
    return out


a, b = moves(sys.argv[1]), moves(sys.argv[2])
for k in sorted(set(a) | set(b), key=lambda k: (float(k[0] or 0), k[1] or '')):
    if a.get(k) != b.get(k):
        x, y = a.get(k, []), b.get(k, [])
        print('z=%s %s: %d -> %d lines, %d differ' % (k[0], k[1], len(x), len(y), sum(1 for p, q in zip(x, y) if p != q) + abs(len(x) - len(y))))
