import sys, re
# Pairs each run of retractions (negative E) with the next de-retraction (E-only positive move) and reports mismatches.
for path in sys.argv[1:]:
    rel = True; retracted = 0.; mism = []; pairs = 0; ln = 0; last_e = 0.
    for line in open(path):
        ln += 1
        if line.startswith('M82'): rel = False
        if line.startswith('M83'): rel = True
        if line.startswith('G92'):
            m = re.search(r'E([-\d.]+)', line); last_e = float(m.group(1)) if m else last_e; continue
        if not re.match(r'G[123] ', line): continue
        m = re.search(r'\bE([-\d.]+)', line.split(';')[0])
        if not m: continue
        v = float(m.group(1)); d = v if rel else v - last_e; last_e = v if not rel else last_e
        xy = re.search(r'\b[XY]', line.split(';')[0]) is not None
        if d < 0: retracted -= d
        elif retracted > 0:
            pairs += 1
            if not xy and abs(d - retracted) > 1e-4: mism.append((ln, round(retracted, 5), d))
            retracted = 0.
    print(path.split('/')[-1], 'pairs', pairs, 'mismatches', len(mism), mism[:4])
