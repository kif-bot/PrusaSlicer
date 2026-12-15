# Per-layer check for the S5 job: in every layer that changed, the extruded length per role, master vs S5.
# Usage: python3 -B layer-checks.py SCRIPTS_DIR RESULTS_DIR OUT_DIR   (reads OUT_DIR/diff, writes changed-layers.txt,
# material-check.txt). Same material: every role within 0.04 mm of its master length.
import sys, json, os
SC, R, O = sys.argv[1:4]; sys.path.insert(0, SC)
import s3diff
def L(s): return ((s[2]-s[0])**2+(s[3]-s[1])**2)**.5
with open(f'{O}/changed-layers.txt', 'w') as cl, open(f'{O}/material-check.txt', 'w') as mc:
    for f in sorted(os.listdir(f'{O}/diff')):
        c = f[:-len('.json')]; j = json.load(open(f'{O}/diff/{f}'))
        if not j['changed']:
            cl.write(f"{c}: no changed layer\n"); continue
        A = s3diff.layers(s3diff.read(f'{R}/out-master/{c}/out.gcode.gz'))
        B = s3diff.layers(s3diff.read(f'{R}/out-s5/{c}/out.gcode.gz'))
        cl.write(f"{c}: changed {len(j['changed'])} of {len(A)} layers: {[x['layer'] for x in j['changed']][:40]}\n")
        worst, bad = 0.0, []
        for x in j['changed']:
            la, lb = A[x['layer']-1], B[x['layer']-1]
            for r in set(la['roles']) | set(lb['roles']):
                dl = abs(sum(map(L, la['roles'].get(r, []))) - sum(map(L, lb['roles'].get(r, []))))
                worst = max(worst, dl)
                if dl > 0.04: bad.append((x['layer'], r, round(dl, 2)))
        mc.write(f"{c}: changed layers {len(j['changed'])}, not same set of segments {sum(not x['same_material'] for x in j['changed'])}, "
                 f"max per-role length difference {worst:.3f} mm, over 0.04 mm: {len(bad)} {bad[:6]}\n")
