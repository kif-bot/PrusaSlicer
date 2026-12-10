#!/bin/sh
# Usage: sh ev107/run.sh <slic3r-app-launcher> ; writes ev107/out.txt
L=$1; cd "$(dirname "$0")"
python3 -c 'import struct
t=[(0,0,0),(20,0,0),(20,20,0),(0,20,0),(0,0,20),(20,0,20),(20,20,20),(0,20,20)]
f=[(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
o=open("cube.stl","wb"); o.write(b"\0"*80+struct.pack("<I",len(f)))
[o.write(struct.pack("<12fH",0,0,0,*t[a],*t[b],*t[c],0)) for a,b,c in f]'
{
echo "== input (2.9.7 INI)"; grep -E '^(avoid_crossing_perimeters_max_detour|filament_load_time|filament_unload_time) ' legacy_2_9_7_mk4s_e2e.ini
echo "== \$ slic3r --load legacy_2_9_7_mk4s_e2e.ini --export-gcode cube.stl -o out.gcode"
"$L" --load legacy_2_9_7_mk4s_e2e.ini --export-gcode cube.stl -o out.gcode 2>&1 | grep -v -i dbus
echo "exit $?"
echo "== the values in the G-code configuration block"
grep -aE '^; (avoid_crossing_perimeters_max_detour|filament_change_time|filament_load_time|filament_unload_time) ' out.gcode || echo "(not in the G-code block)"
} > out.txt 2>&1
