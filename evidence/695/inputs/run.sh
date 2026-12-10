#!/bin/sh
# Usage, from evidence/695 of a checkout of the evidence branch:
#   sh inputs/run.sh <path to slic3r-app-launcher> <output file>
# It expects next to it (in inputs/): Bridges_fail.3mf (the attachment of the upstream report,
# see README.md) and legacy_2_9_7_mk4s_full.ini (src/slic3r-shared/test/data/ of the source tree).
L=$1; O=$(realpath -m "$2"); cd "$(dirname "$0")"; : > "$O"
python3 -c 'import struct
t=[(0,0,0),(20,0,0),(20,20,0),(0,20,0),(0,0,20),(20,0,20),(20,20,20),(0,20,20)]
f=[(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
o=open("cube.stl","wb"); o.write(b"\0"*80+struct.pack("<I",len(f)))
[o.write(struct.pack("<12fH",0,0,0,*t[a],*t[b],*t[c],0)) for a,b,c in f]'
run() { echo "\$ slic3r --export-gcode $*" >> "$O"; "$L" --export-gcode "$@" -o out.gcode >> "$O" 2>&1; echo "exit $?" >> "$O"; echo >> "$O"; }
run Bridges_fail.3mf
run --load legacy_2_9_7_mk4s_full.ini --load unnamed.ini cube.stl
run --load legacy_2_9_7_mk4s_full.ini --load named.ini cube.stl
