#!/usr/bin/env python3
"""Pair the extruding moves of two G-code files (before/after) move by move and classify the
feed rate change of each pair by the real volumetric flow (E x filament area / length x F) against
the volumetric cap (the lower of filament_max_volumetric_speed and max_volumetric_speed).

usage: pairf.py <before.gcode> <after.gcode> [--list N]
Only G1 moves with an XY move and E > 0 are paired. The files must have the same moves (same
X, Y, E text); a mismatch is reported and the file is skipped.
"""
import math
import re
import sys
from collections import Counter, defaultdict

WORD = re.compile(r'([XYZEF])(-?[0-9.]+)')


def moves(path):
    out = []
    em = None
    cfg = {}
    f = None
    role = '?'
    layer = 0
    x = y = None
    with open(path, errors='replace') as fh:
        for line in fh:
            if line.startswith(';TYPE:'):
                role = line[6:].strip()
                continue
            if line.startswith(';LAYER_CHANGE'):
                layer += 1
                continue
            if line.startswith('; extrusion_multiplier ='):
                em = float(line.split('=')[1].split(',')[0])
                continue
            for key in ('filament_diameter', 'filament_max_volumetric_speed', 'max_volumetric_speed'):
                if line.startswith(f'; {key} ='):
                    cfg[key] = float(line.split('=')[1].split(',')[0])
            if line.startswith(('G2 ', 'G3 ')):
                raise SystemExit(f'{path}: has arcs (G2/G3), which this check does not follow; use a file sliced without arc fitting')
            if not line.startswith('G1 ') and not line.startswith('G0 '):
                continue
            code = line.split(';')[0]
            w = dict(WORD.findall(code))
            if 'F' in w:
                f = float(w['F'])
            nx = w.get('X', x)
            ny = w.get('Y', y)
            moved = ('X' in w or 'Y' in w) and (nx, ny) != (x, y)
            if moved and 'E' in w and float(w['E']) > 0 and x is not None:
                d = math.hypot(float(nx) - float(x), float(ny) - float(y))
                out.append(((nx, ny, w['E']), f, role, layer, float(w['E']) / d))
            x, y = nx, ny
    area = math.pi * cfg.get('filament_diameter', 1.75) ** 2 / 4.
    caps = [c for c in (cfg.get('filament_max_volumetric_speed', 0.), cfg.get('max_volumetric_speed', 0.)) if c > 0]
    cap = min(caps) if caps else None
    # real volumetric flow (mm3/s of filament) of each move
    out = [m[:4] + (m[4] * area * m[1] / 60.,) for m in out]
    return out, em, cap


def main():
    before, after = sys.argv[1], sys.argv[2]
    nlist = int(sys.argv[sys.argv.index('--list') + 1]) if '--list' in sys.argv else 10
    mb, em, cap = moves(before)
    ma, em_a, _ = moves(after)
    if em != em_a or em is None:
        print(f'{after}: extrusion multiplier differs or missing ({em} / {em_a})')
        return 1
    if len(mb) != len(ma) or any(b[0] != a[0] for b, a in zip(mb, ma)):
        n = next((i for i, (b, a) in enumerate(zip(mb, ma)) if b[0] != a[0]), min(len(mb), len(ma)))
        print(f'{after}: moves differ ({len(mb)} / {len(ma)}), first at move {n}')
        return 1
    classes = Counter()
    by_role = defaultdict(Counter)
    layers = defaultdict(set)
    other = []
    for (key, fb, role, layer, qb), (_, fa, _, _, qa) in zip(mb, ma):
        # F is written with limited precision: allow the rounding of the written values.
        tol = 0.6 / min(fb, fa) + 2e-3
        r = fa / fb
        at_cap = cap is not None and abs(qa / cap - 1.) <= 0.01
        if abs(r - 1.) <= tol:
            c = 'unchanged' if cap is None or qa <= cap * 1.01 else 'unchanged, over the cap'
        elif r < 1. and at_cap and qb > cap * 1.001:
            c = 'slower, now at the cap (was over it)'
        elif r > 1. and at_cap and qb < cap * 0.99:
            c = 'faster, now at the cap (was below it)'
        elif r > 1. and qa < cap * 0.99 and abs(qb / (cap * em) - 1.) <= 0.01:
            c = 'faster, was at cap*EM, now at the role speed'
        elif abs(r * em - 1.) <= tol and qa <= cap * 1.01:
            c = 'F_before/EM, at or below the cap'
        else:
            c = 'other'
            other.append((layer, role, fb, fa, r, qb, qa))
        classes[c] += 1
        by_role[role][c] += 1
        layers[(role, c)].add(layer)
    print(f'{after}: EM {em}, cap {cap}, {len(mb)} extruding moves: ' + ', '.join(f'{c} {n}' for c, n in sorted(classes.items())))
    for role, cnt in sorted(by_role.items()):
        if set(cnt) - {'unchanged'}:
            print(f'    {role}: ' + ', '.join(f'{c} {n}' for c, n in sorted(cnt.items())))
    changed_layers = defaultdict(set)
    for (role, c), ls in layers.items():
        if not c.startswith('unchanged'):
            changed_layers[role] |= ls
    for role, ls in sorted(changed_layers.items()):
        print(f'    layers with changed {role} moves: {len(ls)} ({min(ls)}..{max(ls)})')
    # Every role against the others: the layers where only the other roles changed.
    for role, ls in sorted(changed_layers.items()):
        rest = set().union(*(o for r, o in changed_layers.items() if r != role))
        if rest:
            print(f'    layers with changed moves of roles other than {role}: {len(rest)}, '
                  f'of them outside the {role} layers: {len(rest - ls)}')
    if other:
        ratios = Counter(round(o[4], 3) for o in other)
        print('    other ratios (ratio: count): ' + ', '.join(f'{r}: {n}' for r, n in ratios.most_common(8)))
        for o in other[:nlist]:
            print(f'    other: layer {o[0]} {o[1]} F {o[2]:g} -> {o[3]:g} (ratio {o[4]:.4f}), flow {o[5]:.2f} -> {o[6]:.2f}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
