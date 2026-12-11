#!/bin/bash
# post135.sh RESULTS_DIR : RESULTS_DIR holds t135/ of run135.sh (logs/, out/{master,fix}/<case>/out.gcode).
# Needs python3 with shapely.
P=$(cd "$(dirname "$0")" && pwd); R=$1/t135
cat "$R/logs/summary.txt"
for c in i135-arachne i135-classic i135-arachne-support; do
  for b in master fix; do echo "== tails $c $b"; python3 -B "$P/tails135.py" "$P" "$R/out/$b/$c/out.gcode" 3.4; done
done
for d in "$R"/out/fix/*/; do c=$(basename "$d")
  case $c in i135*) continue;; esac
  for b in master fix; do echo "== tails $c $b"; python3 -B "$P/tails135.py" "$P" "$R/out/$b/$c/out.gcode" -1; done
done
for d in "$R"/out/fix/*/; do c=$(basename "$d"); echo "== roles $c"
  python3 -B "$P/roles.py" "$P" "$R/out/master/$c/out.gcode" "$R/out/fix/$c/out.gcode"; done
# Binary G-code (a project's own configuration may ask for it): the blocks that differ.
for d in "$R"/out/fix/*/; do c=$(basename "$d")
  if [ "$(head -c 4 "$R/out/fix/$c/out.gcode" 2>/dev/null)" = GCDE ]; then
    echo "== binary $c"; python3 -B "$P/bgcode_blocks.py" "$R/out/master/$c/out.gcode" "$R/out/fix/$c/out.gcode"; fi
done
