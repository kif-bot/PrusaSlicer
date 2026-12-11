#!/bin/bash
# post149.sh RESULTS_DIR : RESULTS_DIR holds t149/ of run149.sh (logs/, out/{master,fix}/<case>/out.gcode).
# Needs python3 with shapely, numpy and matplotlib.
P=$(cd "$(dirname "$0")" && pwd); R=$1/t149
cat "$R/logs/summary.txt"
for c in i149-snug i149-grid i149-organic; do
  for b in master fix; do echo "== $c $b"; python3 -B "$P/anchor149.py" "$P" "$R/out/$b/$c/out.gcode" 10.2 | grep -E 'covers|held|first'; done
done
for d in "$R"/out/fix/*/; do c=$(basename "$d"); echo "== roles $c"
  python3 -B "$P/roles.py" "$P" "$R/out/master/$c/out.gcode" "$R/out/fix/$c/out.gcode"; done
