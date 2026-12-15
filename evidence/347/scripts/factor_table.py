"""Builds the factor-study tables from the G-code of the study build (one directory per factor).
usage: uvx --with shapely python -B factor_table.py <root>
<root>/k<f>/   : 0.4 mm cases sliced with factor f (k1000 = never clips = base)
<root>/s2-k<f>/: the reporter's project as a 0.6 mm copy (r347-n06)
<root>/c-k<f>/, <root>/c6-k<f>/: triangle prisms at 0.4 / 0.6 mm"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from a347b import metrics, toolpath_lines

root = sys.argv[1]
K = ['1000', '0.5', '0.75', '1.0', '1.25', '1.5', '2.0']
def name(k): return 'base' if k == '1000' else k

print('### Tip stand-off by factor\n')
print('Innermost brim path: farthest point from the printed footprint / its length farther than 1 mm; brim length (mm).\n')
print('| factor | reporter 0.4 mm | brim mm | reporter 0.6 mm | brim mm | own 40 mm wedge 0.4 mm | brim mm |')
print('|---|---|---|---|---|---|---|')
for k in K:
    cells = []
    for d, c in (('k', 'r347-3mf'), ('s2-k', 'r347-n06'), ('k', 'w347')):
        f = os.path.join(root, d + k, c + '.gcode')
        if not os.path.exists(f):
            cells += ['-', '-']; continue
        m = metrics(f)
        cells += ['%.2f / %.1f' % (m['inner_max'], m['far']), '%.1f' % m['length']]
    print('| %s | %s |' % (name(k), ' | '.join(cells)))

print('\n### Corners: brim unchanged against base?\n')
print('Isosceles triangle prisms with the given apex angle (the other two corners are (180 - apex) / 2).\n')
print('| case | ' + ' | '.join(name(k) for k in K[1:6]) + ' |')
print('|---|' + '---|' * 5)
for d, sfx in (('c-k', ''), ('c-k', '-classic'), ('c6-k', '-n06')):
    for a in (20, 30, 45, 60, 90):
        c = 'tri%d%s' % (a, sfx)
        base = toolpath_lines(os.path.join(root, d + '1000', c + '.gcode'))
        cells = []
        for k in K[1:6]:
            f = os.path.join(root, d + k, c + '.gcode')
            if not os.path.exists(f):
                cells.append('-')
            elif toolpath_lines(f) == base:
                cells.append('same')
            else:
                cells.append('changed (%.1f mm brim)' % (metrics(f)['length'] - metrics(os.path.join(root, d + '1000', c + '.gcode'))['length']))
        print('| %s | %s |' % (c, ' | '.join(cells)))
