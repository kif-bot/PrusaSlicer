#!/bin/sh
# Usage: run-fallback.sh <build dir> <pair out dir> <out dir>: starts again with the data of a
# pair run whose stored print preset and material 5 no longer exist.
B=$1; P=$2; O=$3
rm -rf "$O"; mkdir -p "$O"; cp -a "$P/home" "$O/home"
python3 - "$O/home"/.config/PrusaSlicer3-dev/configs/preset_selection.json <<'PY'
import json, sys
path = sys.argv[1]
data = json.load(open(path))
data['print'] = {'id': 'removed-print', 'name': '0.25mm OLD'}
data['materials'][4] = {'id': 'removed-material', 'name': 'Old PLA'}
json.dump(data, open(path, 'w'), indent=4)
PY
python3 evidence-88/drive.py "$B" "$O" "$O/home" evidence-88/steps-restart.json app.log 2>&1 | grep -v Openbox > "$O/drive.log"
echo FALLBACK_DONE
