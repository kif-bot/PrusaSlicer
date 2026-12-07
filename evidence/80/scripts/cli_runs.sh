#!/bin/bash
# Usage: cli_runs.sh <launcher> <outdir>
# CLI runs for issue 80: an STL and a 3MF (without a stored preview) sliced to G-code with
# QOI and PNG thumbnails requested; then the same STL with no EGL driver.
set -u
L=$(readlink -f "$1"); O=$(readlink -m "$2"); rm -rf "$O"; mkdir -p "$O/in" "$O/data"
python3 - "$O/in/box.stl" <<'PY'
import sys,struct
# 30x20x15 mm box
x,y,z=30,20,15
v=[(0,0,0),(x,0,0),(x,y,0),(0,y,0),(0,0,z),(x,0,z),(x,y,z),(0,y,z)]
f=[(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
with open(sys.argv[1],'wb') as o:
    o.write(b'\0'*80+struct.pack('<I',len(f)))
    for a,b,c in f: o.write(struct.pack('<3f',0,0,0)+b''.join(struct.pack('<3f',*v[i]) for i in (a,b,c))+b'\0\0')
PY
COMMON=(--datadir "$O/data" --thumbnails=16x16/QOI,313x173/PNG,440x240/PNG --binary-gcode=0)
run() { local name=$1; shift; echo "== $name: $*" >> "$O/commands.txt"; dbus-run-session -- "$@" > "$O/$name.stdout" 2> "$O/$name.stderr"; echo "exit=$?" > "$O/$name.exit"; }
run stl "$L" --export-gcode "${COMMON[@]}" -o "$O/stl.gcode" "$O/in/box.stl"
run export3mf "$L" --export-3mf --datadir "$O/data" -o "$O/in/box.3mf" "$O/in/box.stl"
run 3mf "$L" --export-gcode "${COMMON[@]}" -o "$O/3mf.gcode" "$O/in/box.3mf"
mkdir -p "$O/no-egl-vendors"
__EGL_VENDOR_LIBRARY_DIRS="$O/no-egl-vendors" __EGL_VENDOR_LIBRARY_FILENAMES= run stl-no-gl "$L" --export-gcode "${COMMON[@]}" -o "$O/stl-no-gl.gcode" "$O/in/box.stl"
for g in "$O"/*.gcode; do echo "$(basename "$g"): $(grep -cE '^; thumbnail(_QOI|_JPG)? begin' "$g") thumbnail blocks"; grep -E '^; thumbnail(_QOI|_JPG)? begin' "$g"; done > "$O/summary.txt"
for n in stl export3mf 3mf stl-no-gl; do echo "$n $(cat $O/$n.exit) stderr: $(head -c 400 $O/$n.stderr | tr '\n' ' ')"; done >> "$O/summary.txt"
cat "$O/summary.txt"
