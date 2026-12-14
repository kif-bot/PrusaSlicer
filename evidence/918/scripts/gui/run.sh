#!/bin/bash
# The welcome wizard sets up a CORE One INDX 8T and 4T; the stars of the printer list are clicked;
# then the application starts again with the same settings. Usage: run.sh <build> <out>
B=$1; O=$2
rm -rf "$O"; mkdir -p "$O"
favorites() {  # $1 = name
    python3 -B - "$O/home" <<'PY' > "$O/$1-favorites.txt"
import json, os, sys
for root, _, files in os.walk(sys.argv[1]):
    for f in sorted(files):
        p = os.path.join(root, f)
        if f == 'PrusaSlicer.json':
            a = json.load(open(p)).get('app_settings_advanced', {})
            for k in ('printer_favorite_presets', 'printer_favorite_config_ids', 'printer_favorite_configs'):
                print(k + ':', json.dumps(a.get(k)))
        if f == 'printer_configs.json':
            for c in json.load(open(p))['printer_configs']:
                print('printer configuration:', c.get('config_id'), '/', c.get('config_short_name'), '/ template', c.get('template_id'))
PY
    echo "== $1"; cat "$O/$1-favorites.txt"
}
python3 -B evidence-918/gui/drive.py "$B" "$O" "$O/home" evidence-918/gui/steps-stars.json app-1.log > "$O/drive-1.log" 2>&1
echo "drive 1 exit=$?"; grep -v Openbox "$O/drive-1.log" | grep -v '^step' | tail -n 20
favorites 1-after-clicks
python3 -B evidence-918/gui/drive.py "$B" "$O" "$O/home" evidence-918/gui/steps-restart.json app-2.log > "$O/drive-2.log" 2>&1
echo "drive 2 exit=$?"; grep -v Openbox "$O/drive-2.log" | grep -v '^step' | tail -n 20
favorites 2-after-restart
