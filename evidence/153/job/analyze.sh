#!/bin/bash
# Local: metrics (held = within 0.3 mm of the bead below) and per-layer diffs for the fetched S4 job.
# Usage: analyze.sh SCRIPTS_DIR RESULTS_DIR(e17job/s4) OUT_DIR
set -u
SC=$1; R=$2; O=$3; mkdir -p "$O/metrics" "$O/diff"
V=$(ls -d "$R"/out-* | xargs -n1 basename | sed 's/^out-//')
for c in $(ls "$R/out-master"); do for v in $V; do echo "$c $v"; done; done |
  xargs -P 8 -L1 sh -c 'E17_GAP=0.3 uv run --quiet --no-project --with shapely --with numpy python -B '"$SC"'/e17metrics.py '"$SC"' '"$R"'/out-$1/$0/out.gcode.gz '"$O"'/metrics/$0.$1.json >/dev/null 2>&1'
for c in $(ls "$R/out-master"); do for v in $V; do [ "$v" = master ] && continue
  echo "$c $v: $(python3 -B $SC/s3diff.py "$R/out-master/$c/out.gcode.gz" "$R/out-$v/$c/out.gcode.gz" "$O/diff/$c.$v.json" | head -1)"; done; done > "$O/diff-summary.txt"
python3 -B - "$O" $V <<'PY'
import json, os, sys
o, vs = sys.argv[1], sys.argv[2:]
vs = ['master'] + [v for v in vs if v != 'master']
cases = sorted({f.split('.')[0] for f in os.listdir(o + '/metrics')})
keys = [('runs in air', lambda d: d['bridge_air'] + d['bridge_layerfloat']), ('loops in air', lambda d: d['perim_air']),
        ('floating bridge ends', lambda d: f"{d['bridge_ends_float']}/{d['bridge_ends']}"), ('in air, end held', lambda d: d['bridge_rev']), ('unsupported overhang perimeter mm', lambda d: round(d.get('overhang_unsupported_mm', 0.0), 1)),
        ('travel mm', lambda d: d['travel_mm'])]
with open(o + '/table.md', 'w') as f:
    f.write('| case | ' + ' | '.join(f'{k} ({"/".join(vs)})' for k, _ in keys) + ' |\n|' + '---|' * (len(keys) + 1) + '\n')
    for c in cases:
        ds = [json.load(open(f'{o}/metrics/{c}.{v}.json')) for v in vs]
        f.write(f'| {c} | ' + ' | '.join(' / '.join(str(fn(d)) for d in ds) for _, fn in keys) + ' |\n')
print(open(o + '/table.md').read())
PY
cat "$O/diff-summary.txt"
