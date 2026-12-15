"""Checks that two G-code files have the same non-Skirt/Brim extrusions (all layers, arcs sampled) and prints the
layer-0 Skirt/Brim length of both.  usage: python3 -B nonbrim_equal.py <base.gcode> <head.gcode>"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gana

def split(path):
    polys, _ = gana.parse(path)
    other = sorted((q['layer'], str(q['type']), tuple((round(x, 3), round(y, 3)) for x, y in q['pts'])) for q in polys if q['type'] != 'Skirt/Brim')
    brim = sum(gana.length(q) for q in polys if q['type'] == 'Skirt/Brim' and q['layer'] == 0)
    return other, brim

a, ba = split(sys.argv[1]); b, bb = split(sys.argv[2])
print('%-20s non-brim extrusions %s, Skirt/Brim %.1f -> %.1f mm' % (os.path.basename(sys.argv[1]), 'equal' if a == b else 'DIFFERENT', ba, bb))
