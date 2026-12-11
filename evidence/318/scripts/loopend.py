#!/usr/bin/env python3
"""Print the G-code from the last extrusion of the external perimeter loop on the layer at Z (default 5.0)
up to the first travel that reaches the layer Z again, with the Z of every line, and report every
travel or wipe XY move that starts below the layer Z on any layer."""
import re, sys
path = sys.argv[1]
target = float(sys.argv[2]) if len(sys.argv) > 2 else 5.0
lines = open(path).read().split('\n')
z = 0.0; layer_z = 0.0; ext_layer_z = None; role = ''
low = []
ext_idx = {}
def val(l, k):
    m = re.search(r'(?:^|\s)' + k + r'(-?[\d.]+)', l.split(';')[0])
    return float(m.group(1)) if m else None
for i, l in enumerate(lines):
    if l.startswith(';Z:'):
        layer_z = float(l[3:]); continue
    if l.startswith(';TYPE:'):
        role = l[6:]; continue
    if not (l.startswith('G1') or l.startswith('G2') or l.startswith('G3')):
        continue
    x, y, nz, e = val(l, 'X'), val(l, 'Y'), val(l, 'Z'), val(l, 'E')
    xy = x is not None or y is not None
    if xy and e is not None and e > 0:
        ext_layer_z = layer_z
        if role == 'External perimeter' and abs(layer_z - target) < 1e-6:
            ext_idx.setdefault('last', i)
            ext_idx['last'] = i
    elif xy and ext_layer_z is not None and z < ext_layer_z - 1e-6:
        low.append((i + 1, z, ext_layer_z, l))
    if nz is not None:
        z = nz
print('%s: XY moves (travel or wipe) starting below the layer Z: %d' % (path.split('/')[-1], len(low)))
for r in low[:3]:
    print('   line %d at z %.3f (layer %.2f): %s' % r)
i = ext_idx['last']
# show 3 lines before, then until the first travel move after the retract
out = []
for k in range(i - 2, min(i + 14, len(lines))):
    out.append('%6d  %s' % (k + 1, lines[k]))
    if k > i and 'F21000' in lines[k] or lines[k].startswith(';TYPE:') and k > i:
        break
print('\n'.join(out))
