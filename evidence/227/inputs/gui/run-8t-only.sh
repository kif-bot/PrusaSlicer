#!/bin/sh
# The welcome wizard sets up a CORE One INDX 8T only; then the printer list. Usage: run-8t-only.sh <build> <out>
B=$1; O=$2
rm -rf "$O"; mkdir -p "$O"
python3 -B evidence-227/gui/drive.py "$B" "$O" "$O/home" evidence-227/gui/steps-8t-only.json app.log > "$O/drive.log" 2>&1
echo "drive exit=$?"; grep -v Openbox "$O/drive.log" | tail -12
python3 -B - "$O/home" <<'PY' > "$O/favorites.txt"
import json, os, sys
for root, _, files in os.walk(sys.argv[1]):
    for f in files:
        p = os.path.join(root, f)
        if f == 'PrusaSlicer.json':
            a = json.load(open(p)).get('app_settings_advanced', {})
            for k in ('printer_favorite_presets', 'printer_favorite_config_ids', 'printer_favorite_configs'):
                print(k + ':', json.dumps(a.get(k)))
        if f == 'printer_configs.json':
            for c in json.load(open(p))['printer_configs']:
                print('printer configuration:', c.get('config_id'), '/', c.get('config_short_name'), '/ template', c.get('template_id'))
PY
cat "$O/favorites.txt"
