"""#176: count the changed regions whose pockets get worse or better, from the details of compare_176.py.
A region counts when its largest pocket (or its pockets in total) differ by more than the threshold in mm^2.
Usage: region_counts.py <threshold> <details.txt>..."""
import re, sys
from collections import Counter
R = re.compile(r'largest pocket ([\d.]+) -> ([\d.]+) mm2, pockets ([\d.]+) -> ([\d.]+) mm2, double coverage ([\d.]+) -> ([\d.]+)')
T = float(sys.argv[1])
for path in sys.argv[2:]:
    case = None; n = 0; lw = lb = tw = tb = 0; tws = tbs = 0.0; lwc = Counter(); twc = Counter(); dc = [0.0, 0.0]
    for line in open(path):
        if not line.startswith(' '):
            case = line.strip(); continue
        m = R.search(line)
        if not m: continue
        n += 1
        a, b, c, d, e, f = map(float, m.groups())
        dc[0] += e; dc[1] += f
        if b > a + T: lw += 1; lwc[case] += 1
        elif b < a - T: lb += 1
        if d > c + T: tw += 1; tws += d - c; twc[case] += 1
        elif d < c - T: tb += 1; tbs += c - d
    print(f'{path.split("/")[-2]}: regions {n}; largest pocket worse {lw}, better {lb}; total worse {tw} (+{tws:.3f} mm2), better {tb} (-{tbs:.3f} mm2); double coverage {dc[0]:.3f} -> {dc[1]:.3f}')
    print('  largest worse by case:', dict(lwc)); print('  total worse by case:', dict(twc))
