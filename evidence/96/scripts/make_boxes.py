#!/usr/bin/env python3
"""Writes two binary STL boxes at fixed bed positions for a CORE One (250 x 220 mm bed):
tall.stl, 20 x 20 x 150 mm at X 100-120, Y 110-130 (behind), and
short.stl, 20 x 20 x 5 mm at X 100-120, Y 60-80 (in front).
Printed tall first, the X gantry behind the nozzle passes over the tall box while the short one is
printed."""
import struct, sys


def box(path, x0, y0, sx, sy, sz):
    v = [(x0 + dx * sx, y0 + dy * sy, dz * sz) for dz in (0, 1) for dy in (0, 1) for dx in (0, 1)]
    f = [(0, 2, 3), (0, 3, 1), (4, 5, 7), (4, 7, 6), (0, 1, 5), (0, 5, 4),
         (2, 6, 7), (2, 7, 3), (0, 4, 6), (0, 6, 2), (1, 3, 7), (1, 7, 5)]
    with open(path, 'wb') as out:
        out.write(b'\0' * 80 + struct.pack('<I', len(f)))
        for a, b, c in f:
            out.write(struct.pack('<3f', 0, 0, 0) + struct.pack('<9f', *v[a], *v[b], *v[c]) + b'\0\0')


d = sys.argv[1] if len(sys.argv) > 1 else '.'
box(d + '/tall.stl', 100, 110, 20, 20, 150)
box(d + '/short.stl', 100, 60, 20, 20, 5)
