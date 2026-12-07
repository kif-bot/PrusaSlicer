#!/bin/bash
# Usage: gui_vs_cli.sh <build dir> <outdir>
# One project, its G-code exported by the desktop app (Xvfb, Mesa llvmpipe) and by the CLI.
set -u
BUILD=$(readlink -f "$1"); O=$(readlink -m "$2"); rm -rf "$O"; mkdir -p "$O"
HERE=$(dirname "$(readlink -f "$0")")
L=$BUILD/src/slic3r-app-launcher/slic3r-app-launcher
python3 - "$O/box.stl" <<'PY'
import sys,struct
import os; x,y,z=(float(v) for v in os.environ.get("BOX","30,20,15").split(","))
v=[(0,0,0),(x,0,0),(x,y,0),(0,y,0),(0,0,z),(x,0,z),(x,y,z),(0,y,z)]
f=[(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
with open(sys.argv[1],'wb') as o:
    o.write(b'\0'*80+struct.pack('<I',len(f)))
    for a,b,c in f: o.write(struct.pack('<3f',0,0,0)+b''.join(struct.pack('<3f',*v[i]) for i in (a,b,c))+b'\0\0')
PY
mkdir -p "$O/data"
dbus-run-session -- "$L" --export-3mf --datadir "$O/data" --thumbnails=16x16/QOI,313x173/PNG,440x240/PNG --binary-gcode=0 -o "$O/project.3mf" "$O/box.stl" > "$O/export3mf.log" 2>&1; echo "export3mf exit=$?"
dbus-run-session -- "$L" --export-gcode --datadir "$O/data" -o "$O/cli.gcode" "$O/project.3mf" > "$O/cli.log" 2>&1; echo "cli exit=$?"
# The desktop app uses the data directory of the CLI runs, with the first-start wizard done.
python3 -I - "$O/data/shared_runtime/PrusaSlicer.json" <<'PY'
import json,sys
p=sys.argv[1]; j=json.load(open(p)); j["app_config_settings"]["initialized"]=True
json.dump(j,open(p,"w"),indent=2)
PY
DATADIR="$O/data" bash "$HERE/gui_export.sh" "$BUILD" "$O/project.3mf" "$O/gui.gcode" "$O/gui-work" > "$O/gui.log" 2>&1; echo "gui done"
for g in cli gui; do echo "$g: $(grep -E '^; thumbnail(_QOI|_JPG)? begin' "$O/$g.gcode" 2>/dev/null | tr '\n' ' ')"; done
