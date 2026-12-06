#!/bin/bash
# Usage: evidence/447/run.sh <outdir>. Runs from the workdir root.
set -u
L=$PWD/build/src/slic3r-app-launcher/slic3r-app-launcher
OUT=$PWD/$1; rm -rf "$OUT"; mkdir -p "$OUT"
W=/tmp/r447; rm -rf $W; mkdir -p $W/profile; cd $W
export HOME=$W/profile XDG_CONFIG_HOME=$W/profile XDG_CACHE_HOME=$W/profile; unset SLIC3R_LOGLEVEL
python3 - <<'PY'
import struct
v=[(0,0,0),(20,0,0),(20,20,0),(0,20,0),(0,0,20),(20,0,20),(20,20,20),(0,20,20)]
f=[(0,3,2),(0,2,1),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(3,7,6),(3,6,2),(0,4,7),(0,7,3),(1,2,6),(1,6,5)]
with open('cube.stl','w') as o:
    o.write('solid cube\n')
    for t in f:
        o.write('facet normal 0 0 0\nouter loop\n'+''.join('vertex %d %d %d\n'%v[i] for i in t)+'endloop\nendfacet\n')
    o.write('endsolid cube\n')
PY
run() { name=$1; shift; echo "\$ prusa-slicer $*" > "$OUT/$name.cmd"; "$L" --datadir datadir "$@" > "$OUT/$name.stdout" 2> "$OUT/$name.stderr"; echo $? > "$OUT/$name.exit"; }
run info-loglevel0 --loglevel 0 --info cube.stl
run info-default --info cube.stl
run query-printer-models --query-printer-models
python3 - "$OUT/query-printer-models.stdout" > "$OUT/query-printer-models.json-check" <<'PY'
import json, sys
try:
    json.load(open(sys.argv[1]))
    print('stdout is valid JSON')
except ValueError as e:
    print('stdout is NOT valid JSON:', e)
PY
# Keep the transcripts free of the temporary work dir.
sed -i -E "s#$W#<tmp>#g" "$OUT"/*
