# Per-layer checks for analyze-r2 output: which changed layers have bridge infill and overhang perimeters on
# master, and the per-role extruded length difference in layers whose material is not exactly the same.
# Usage: python3 -B layer-checks.py SCRIPTS_DIR RESULTS_DIR OUT_DIR [VARIANT...]   (writes changed-layers.txt, material-check.txt)
# Default variants r1 r2 (plus the r1->r2 pair); otherwise master vs each variant given.
import sys, json, os
SC, R, O = sys.argv[1:4]; sys.path.insert(0, SC)
import s3diff
def L(s): return ((s[2]-s[0])**2+(s[3]-s[1])**2)**.5
cache = {}
def lay(v, c):
    if (v, c) not in cache: cache[(v, c)] = s3diff.layers(s3diff.read(f'{R}/out-{v}/{c}/out.gcode.gz'))
    return cache[(v, c)]
VS = sys.argv[4:]
pairs = [('master', v, f'{O}/diff', f'.{v}.json') for v in (VS or ('r1', 'r2'))] + ([] if VS else [('r1', 'r2', f'{O}/diff-r1r2', '.json')])
with open(f'{O}/changed-layers.txt', 'w') as cl, open(f'{O}/material-check.txt', 'w') as mc:
    for a, b, d, suf in pairs:
        for f in sorted(os.listdir(d)):
            if not f.endswith(suf) or (suf == '.json' and f.count('.') > 1): continue
            c = f[:-len(suf)]; j = json.load(open(f'{d}/{f}'))
            if not j['changed']: continue
            A, B = lay(a, c), lay(b, c)
            both, bonly, none = [], [], []
            for x in j['changed']:
                r = set(A[x['layer']-1]['roles'])
                (both if 'Bridge infill' in r and 'Overhang perimeter' in r else bonly if 'Bridge infill' in r else none).append(x['layer'])
            cl.write(f"{a}->{b} {c}: changed {len(j['changed'])}: bridge+overhang {len(both)}, bridge without overhang {len(bonly)} {bonly[:8]}, no bridge {len(none)} {none[:12]}\n")
            bad = [x for x in j['changed'] if not x['same_material']]
            if not bad: continue
            worst, roles = 0, set()
            for x in bad:
                la, lb = A[x['layer']-1], B[x['layer']-1]
                for r in set(la['roles']) | set(lb['roles']):
                    dl = abs(sum(map(L, la['roles'].get(r, []))) - sum(map(L, lb['roles'].get(r, []))))
                    worst = max(worst, dl)
                    if dl > 0.05: roles.add((x['layer'], r, round(dl, 2)))
            mc.write(f"{a}->{b} {c} layers with moved start points {len(bad)} max per-role length difference {worst:.3f} mm {sorted(roles)[:5]}\n")
