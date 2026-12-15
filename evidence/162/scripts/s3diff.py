#!/usr/bin/env python3
"""Compare two G-codes of the same model layer by layer (E17 S3').

Usage: s3diff.py MASTER.gcode[.gz] FIX.gcode[.gz] [OUT.json]

Per layer (split at ;LAYER_CHANGE):
- identical: the motion lines (G0/G1/G2/G3, ignoring F and E values) are the same;
- changed: lists the roles whose extrusions differ in order or direction, and whether the
  layer's extruded segments are the same as an unordered set of undirected segments
  (same material, only order/direction changed).
A changed layer is "bridge-only" when every role whose extrusion sequence differs is Bridge infill.
"""
import gzip
import json
import re
import sys
from collections import Counter

NUM = re.compile(r'([XYZEF])(-?\d*\.?\d+)')


def read(path):
    op = gzip.open if path.endswith('.gz') else open
    with op(path, 'rt', errors='replace') as f:
        return f.read().splitlines()


def layers(lines):
    out, cur = [], None
    x = y = 0.0
    rel_e = True
    e_last = 0.0
    role = ''
    for raw in lines:
        line = raw.split(';', 1)
        cmd = line[0].strip()
        comment = line[1].strip() if len(line) > 1 else ''
        if comment == 'LAYER_CHANGE':
            cur = {'moves': [], 'extr': [], 'roles': {}}
            out.append(cur)
            continue
        if comment.startswith('TYPE:'):
            role = comment[5:]
            continue
        if cmd.startswith('M82'):
            rel_e = False
        elif cmd.startswith('M83'):
            rel_e = True
        elif cmd.startswith('G92'):
            m = dict((k, float(v)) for k, v in NUM.findall(cmd))
            if 'E' in m:
                e_last = m['E']
        if not cmd.startswith(('G0', 'G1', 'G2', 'G3')):
            continue
        m = dict((k, float(v)) for k, v in NUM.findall(cmd))
        nx, ny = m.get('X', x), m.get('Y', y)
        de = 0.0
        if 'E' in m:
            de = m['E'] if rel_e else m['E'] - e_last
            if not rel_e:
                e_last = m['E']
        if cur is not None and (nx, ny) != (x, y):
            cur['moves'].append((round(nx, 3), round(ny, 3), de > 0))
            if de > 0:
                seg = (round(x, 3), round(y, 3), round(nx, 3), round(ny, 3))
                cur['extr'].append((role, seg))
                cur['roles'].setdefault(role, []).append(seg)
        x, y = nx, ny
    return out


def undirected(segs):
    return Counter(tuple(sorted([(s[0], s[1]), (s[2], s[3])])) for s in segs)


def compare(a, b):
    res = {'layers_master': len(a), 'layers_fix': len(b), 'changed': [], 'identical': 0}
    for i, (la, lb) in enumerate(zip(a, b)):
        if la['moves'] == lb['moves']:
            res['identical'] += 1
            continue
        roles = sorted(set(la['roles']) | set(lb['roles']))
        diff_roles = [r for r in roles if la['roles'].get(r) != lb['roles'].get(r)]
        same_material = undirected(s for _, s in la['extr']) == undirected(s for _, s in lb['extr'])
        per_role_material = {r: undirected(la['roles'].get(r, [])) == undirected(lb['roles'].get(r, [])) for r in diff_roles}
        res['changed'].append({
            'layer': i + 1,
            'roles_changed': diff_roles,
            'same_material': same_material,
            'same_material_per_role': per_role_material,
            'bridge_only': bool(diff_roles) and all(r == 'Bridge infill' for r in diff_roles),
            'travel_only': not diff_roles,
        })
    res['changed_count'] = len(res['changed'])
    res['bridge_only_count'] = sum(c['bridge_only'] for c in res['changed'])
    res['travel_only_count'] = sum(c['travel_only'] for c in res['changed'])
    res['non_bridge_changes'] = [c for c in res['changed'] if not c['bridge_only'] and not c['travel_only']]
    res['all_same_material'] = all(c['same_material'] for c in res['changed'])
    return res


def main():
    a, b = layers(read(sys.argv[1])), layers(read(sys.argv[2]))
    res = compare(a, b)
    if len(sys.argv) > 3:
        with open(sys.argv[3], 'w') as f:
            json.dump(res, f, indent=1)
    print(f"layers {res['layers_master']}/{res['layers_fix']} identical {res['identical']} changed {res['changed_count']} "
          f"(bridge-only {res['bridge_only_count']}, travel-only {res['travel_only_count']}, "
          f"other {len(res['non_bridge_changes'])}); same material in all changed layers: {res['all_same_material']}")
    for c in res['non_bridge_changes']:
        print(f"  layer {c['layer']}: roles {c['roles_changed']} same material {c['same_material']}")


if __name__ == '__main__':
    main()
