#!/bin/bash
# Spiral vase cases of the corpus. spiral_vase has no command line switch and a plain --load of `spiral_vase = 1`
# is overridden by the print preset, so the CORE One presets are saved as a PrusaSlicer 3.0 configuration, spiral
# vase is set in it as a print value, and the configuration is loaded instead of the presets.
# Usage: vase.sh <launcher-master> <launcher-head> <out-dir>; run from the root of the source tree.
set -u
LM=$1; LH=$2; OUT=$3
mkdir -p "$OUT/master" "$OUT/head"
CORE=(--printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm SPEED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4")
VASE=$OUT/vase.json
HOME=$OUT/home-save "$LM" "${CORE[@]}" --save "$VASE" > "$OUT/save.log" 2>&1
python3 -B - "$VASE" <<'PY'
import json, sys
path = sys.argv[1]
config = json.load(open(path))
count = 0
def visit(node):
    global count
    if isinstance(node, dict):
        for key, value in node.items():
            if key == "spiral_vase" and isinstance(value, bool):
                node[key] = True
                count += 1
            else:
                visit(value)
    elif isinstance(node, list):
        for value in node:
            visit(value)
visit(config)
json.dump(config, open(path, "w"), indent=2)
print(f"spiral_vase set in {count} place(s)")
PY
: > "$OUT/runs.txt"
for m in pyramid 20mm_cube; do
  for ramp in ramp noramp; do
    if [ $ramp = ramp ]; then R=--travel-ramping-lift; else R=--no-travel-ramping-lift; fi
    for b in master head; do
      L=$LM; [ $b = head ] && L=$LH
      c=$m-vase-$ramp
      HOME=$OUT/$b/home-$c timeout 1800 "$L" --export-gcode --binary-gcode=0 --load "$VASE" $R \
        --gcode-label-objects firmware tests/data/$m.obj --output "$OUT/$b/$c.gcode" > "$OUT/$b/$c.log" 2>&1
      echo "$b $c rc=$?" >> "$OUT/runs.txt"
    done
  done
done
