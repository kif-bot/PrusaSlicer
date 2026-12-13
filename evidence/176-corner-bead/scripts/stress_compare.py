"""Compare the #176 stress runs. Usage: stress_compare.py <base.txt> <head.txt> [label]
Per instance (shape, nozzle, perimeters): lines, junctions, min/max width, widths <= 0, dots, retraced junctions,
retraced length, degenerate lines, pockets (count, largest, total; holes up to 1 mm^2 of the coverage model),
length x width, input area and overlap (sum of each line's own coverage minus the union)."""
import sys
from collections import defaultdict
COLS = ['lines', 'junctions', 'wmin', 'wmax', 'nonpos', 'dots', 'retraced', 'retrace_len', 'degenerate', 'pockets',
        'largest', 'total', 'flow', 'area', 'overlap']
def load(path):
    out = {}
    for line in open(path, errors='replace'):
        if not line.startswith('STRESS\t'):
            continue
        f = line.rstrip('\n').split('\t')
        out[(f[1], f[2], int(f[3]))] = dict(zip(COLS, map(float, f[4:])))
    return out
def kind(name):
    return name.split('_')[0].rstrip('h') if name.startswith('blob') is False else 'blob'
b, h = load(sys.argv[1]), load(sys.argv[2])
label = sys.argv[3] if len(sys.argv) > 3 else 'head'
print(f'# Stress run: base vs {label}\n')
print(f'- instances: base {len(b)}, {label} {len(h)}; missing in {label}: {len(set(b) - set(h))}, missing in base: {len(set(h) - set(b))}')
keys = sorted(set(b) & set(h))
changed = [k for k in keys if any(abs(b[k][c] - h[k][c]) > 1e-9 for c in ('lines', 'junctions', 'wmin', 'wmax', 'flow'))]
print(f'- changed instances: {len(changed)} of {len(keys)} (0.4 nozzle: {sum(k[1]=="0.4" for k in changed)}, 0.8 nozzle: {sum(k[1]=="0.8" for k in changed)})')
byk = defaultdict(int)
for k in changed: byk[kind(k[0])] += 1
print('- changed by shape: ' + ', '.join(f'{s} {n}' for s, n in sorted(byk.items())))
for c in ('nonpos', 'degenerate'):
    print(f'- {c}: base {sum(b[k][c] for k in keys):.0f}, {label} {sum(h[k][c] for k in keys):.0f}')
rb = [k for k in keys if b[k]['retraced'] > 0]; rh = [k for k in keys if h[k]['retraced'] > 0]
print(f'- out-and-back: base {len(rb)} instances ({sum(b[k]["retrace_len"] for k in rb):.3f} mm), {label} {len(rh)} instances ({sum(h[k]["retrace_len"] for k in rh):.3f} mm)')
for k in rh: print(f'  - {k[0]} nozzle {k[1]} perimeters {k[2]}: {h[k]["retraced"]:.0f} junctions, {h[k]["retrace_len"]:.3f} mm (base {b[k]["retrace_len"]:.3f})')
print(f'- dots: base {sum(b[k]["dots"] for k in keys):.0f}, {label} {sum(h[k]["dots"] for k in keys):.0f}')
for noz in ('0.4', '0.8'):
    ch = [k for k in changed if k[1] == noz]
    if ch: print(f'- narrowest junction over changed instances, nozzle {noz}: base {min(b[k]["wmin"] for k in ch):.3f}, {label} {min(h[k]["wmin"] for k in ch):.3f} mm')
eps = 0.005
worse_l = [k for k in keys if h[k]['largest'] > b[k]['largest'] + eps]
better_l = [k for k in keys if h[k]['largest'] < b[k]['largest'] - eps]
worse_t = [k for k in keys if h[k]['total'] > b[k]['total'] + eps]
better_t = [k for k in keys if h[k]['total'] < b[k]['total'] - eps]
print(f'- largest pocket (more than {eps} mm2 apart): worse in {len(worse_l)}, better in {len(better_l)}')
print(f'- pockets in total: worse in {len(worse_t)} (+{sum(h[k]["total"]-b[k]["total"] for k in worse_t):.3f} mm2), better in {len(better_t)} ({sum(h[k]["total"]-b[k]["total"] for k in better_t):.3f} mm2); all: {sum(b[k]["total"] for k in keys):.3f} -> {sum(h[k]["total"] for k in keys):.3f} mm2')
new_p = [k for k in keys if b[k]['largest'] <= eps and h[k]['largest'] > eps]
print(f'- new pockets where base had none: {len(new_p)}')
for k in sorted(worse_t, key=lambda k: b[k]['total'] - h[k]['total'])[:25]:
    print(f'  - {k[0]} nozzle {k[1]} perimeters {k[2]}: largest {b[k]["largest"]:.3f} -> {h[k]["largest"]:.3f}, total {b[k]["total"]:.3f} -> {h[k]["total"]:.3f} mm2, dots {b[k]["dots"]:.0f} -> {h[k]["dots"]:.0f}, lines {b[k]["lines"]:.0f} -> {h[k]["lines"]:.0f}')
fb = sum(b[k]['flow'] for k in changed); fh = sum(h[k]['flow'] for k in changed); ar = sum(b[k]['area'] for k in changed)
ob = sum(b[k]['overlap'] for k in changed); oh = sum(h[k]['overlap'] for k in changed)
if changed:
    print(f'- changed instances: length x width {fb:.1f} -> {fh:.1f} mm2 ({(fh/fb-1)*100:+.2f}%) against an input area of {ar:.1f} mm2; overlap {ob:.2f} -> {oh:.2f} mm2')
    print(f'- largest flow/area ratio: base {max(b[k]["flow"]/b[k]["area"] for k in keys):.4f}, {label} {max(h[k]["flow"]/h[k]["area"] for k in keys):.4f}')
