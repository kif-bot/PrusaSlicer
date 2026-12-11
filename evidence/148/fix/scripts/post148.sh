#!/bin/bash
# post148.sh FETCHED_T148: measurements on the fetched i148 bed-1 G-codes, master against the fix.
# Unsupported share and longest unsupported run of the extruder-3/-5 walls (T2/T4) and of the T1 walls at the
# defect layers, per-role lengths there, per-role totals of the whole bed.
set -u
PY="uv run --quiet --no-project --with shapely python -B"
T=$1; SC=$(dirname "$0")/../../scripts
for b in master fix; do
  g=$T/out/$b/i148/out_bed1.gcode; echo "=== $b"
  for z in 1.4 10.8; do for t in 1 2 4; do $PY "$SC/support148.py" "$SC" "$g" $z $t; done; done
  python3 -B "$SC/stats.py" "$SC" "$g" 1.0,1.2,1.4,10.4,10.6,10.8
  python3 -B - "$SC" "$g" <<'PY'
import sys, math, collections
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
d = collections.defaultdict(float)
for l in gp.parse(sys.argv[2]):
    for r, t, w, x0, y0, x1, y1, e in l['segs']:
        if e: d[r] += math.hypot(x1 - x0, y1 - y0)
print('bed 1 totals (mm):', {k: round(v) for k, v in sorted(d.items())})
PY
done
# Synthetic MMU models: share of the walls over air (T2 the part, T1 the box around it) at every layer where they change.
for c in mmu-funnel mmu-sphere; do for b in master fix; do
  g=$T/out/$b/$c/out.gcode; [ -s "$g" ] || continue; echo "=== $c $b"
  for t in 1 2; do for z in 4.2 5.0 6.0 7.0 8.2; do $PY "$SC/support148.py" "$SC" "$g" $z $t; done; done
done; done
