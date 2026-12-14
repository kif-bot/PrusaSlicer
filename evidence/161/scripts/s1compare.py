"""E17 S1: master vs fix per case. Usage: python3 -B s1compare.py SCRIPTS_DIR RESULTS_DIR (with out-master/ out-fix/).
Writes the metrics of each case to RESULTS_DIR/metrics/<A_DIR or B_DIR>/<case>.json (or under MET_DIR) and prints a table: EbI, perimeter starts in air (all / gap >= 0.3 mm),
pRev (all / gap >= 0.3 mm), travel, and how many printed layers differ in their moves."""
import sys, os, gzip, json, subprocess, hashlib, re
S, R = sys.argv[1], sys.argv[2]
# The two slice sets to compare, relative to RESULTS_DIR (default out-master, out-fix).
A_DIR, B_DIR = os.environ.get('A_DIR', 'out-master'), os.environ.get('B_DIR', 'out-fix')
MET = os.environ.get('MET_DIR', os.path.join(R, 'metrics'))
cases = sorted(set(os.listdir(os.path.join(R, A_DIR))) | set(os.listdir(os.path.join(R, B_DIR))))
only = sys.argv[3:]  # optional case filter

def layers(path):
    out, cur = [], []
    with gzip.open(path, 'rt', errors='replace') as f:
        for line in f:
            if line.startswith(';LAYER_CHANGE'):
                out.append(hashlib.md5(''.join(cur).encode()).hexdigest()); cur = []
            elif line[:2] in ('G0', 'G1', 'G2', 'G3'):
                cur.append(line.split(';')[0].strip() + '\n')
    out.append(hashlib.md5(''.join(cur).encode()).hexdigest())
    return out

rows = []
for c in cases:
    if only and c not in only: continue
    g = {'master': os.path.join(R, A_DIR, c, 'out.gcode.gz'), 'fix': os.path.join(R, B_DIR, c, 'out.gcode.gz')}
    if not all(os.path.exists(p) for p in g.values()):
        rows.append((c, None)); continue
    m = {}
    for v, p in g.items():
        j = os.path.join(MET, (A_DIR if v == 'master' else B_DIR).replace('/', '_'), c + '.json'); os.makedirs(os.path.dirname(j), exist_ok=True)
        if not os.path.exists(j):
            subprocess.run([sys.executable, '-B', os.path.join(S, 'e17metrics_s1.py'), S, p, j], check=True, stdout=subprocess.DEVNULL)
        m[v] = json.load(open(j))
        tmp = p[:-3]
        if os.path.exists(tmp): os.remove(tmp)
    la, lb = layers(g['master']), layers(g['fix'])
    diff = sum(1 for a, b in zip(la, lb) if a != b) + abs(len(la) - len(lb))
    rows.append((c, m, diff, len(la)))

def q(d, k): return d.get(k, 0)
print(f"{'case':30} {'diffL':>9} {'EbI m':>8} {'EbI f':>8} {'air m':>7} {'air f':>7} {'pRev m':>7} {'pRev f':>7} {'trav m':>8} {'trav f':>8} {'dTrav%':>6}")
for r in rows:
    if r[1] is None:
        print(f"{r[0]:30} missing"); continue
    c, m, diff, n = r; a, b = m['master'], m['fix']
    dt = 100. * (b['travel_mm'] - a['travel_mm']) / a['travel_mm'] if a['travel_mm'] else 0.
    print(f"{c:30} {diff:4}/{n:<4} {a['ext_before_inner_mm']:8.1f} {b['ext_before_inner_mm']:8.1f} "
          f"{a['perim_air']:3}/{q(a,'perim_air_03'):<3} {b['perim_air']:3}/{q(b,'perim_air_03'):<3} "
          f"{a['perim_rev']:3}/{q(a,'perim_rev_03'):<3} {b['perim_rev']:3}/{q(b,'perim_rev_03'):<3} "
          f"{a['travel_mm']:8.0f} {b['travel_mm']:8.0f} {dt:6.1f}")
