#!/usr/bin/env bash
# usage: corpus.sh <build-dir> <out-dir> <input-dir>
# Slices the model of #130 in spiral vase with the profiles of the E14 corpus, and a 20 mm cube.
# The output directory must not exist. Exits non-zero if a slice fails.
# <input-dir> holds:
#   bottle130.stl   the model of #130: the attachment "water_bottle.zip" of the original report,
#                   its 3MF converted with python3 evidence/126/tostl.py <3mf> bottle130.stl
#   vase-len.json   the #130 profile of evidence/130 (XL 2T, spiral vase, retract on layer change,
#   vase-fw.json    0.8 mm retraction or firmware retraction, wipe, minimum travel 0)
set -u
[ $# = 3 ] || { echo "usage: $0 <build-dir> <out-dir> <input-dir>" >&2; exit 2; }
[ -e "$2" ] && { echo "$2 exists, give a new directory" >&2; exit 2; }
IN=$(realpath "$3") || exit 2
mkdir -p "$2" || exit 2
B=$(realpath "$1")/src/slic3r-app-launcher/slic3r-app-launcher; OUT=$(realpath "$2")
export HOME=$OUT/home; mkdir "$HOME"
python3 - "$IN" "$OUT" <<'PY'
import json, sys
src, out = sys.argv[1], sys.argv[2]
s = 20.0
v = [(x, y, z) for x in (0, s) for y in (0, s) for z in (0, s)]
f = [(0,2,3,1),(4,5,7,6),(0,1,5,4),(2,6,7,3),(0,4,6,2),(1,3,7,5)]
with open(out + '/cube.stl', 'w') as o:
    o.write('solid c\n')
    for a, b, c, d in f:
        for t in ((a, b, c), (a, c, d)):
            o.write(' facet normal 0 0 0\n  outer loop\n')
            for i in t: o.write('   vertex %g %g %g\n' % v[i])
            o.write('  endloop\n endfacet\n')
    o.write('endsolid c\n')
# The same profile with a minimum travel of 1.5 mm before a retraction.
d = json.load(open(src + '/vase-len.json'))
c = d['configuration']
c['print_settings']['retract_before_travel'] = 1.5
c['toolprint_settings']['retract_before_travel'] = [1.5] * len(c['toolprint_settings']['retract_before_travel'])
json.dump(d, open(out + '/vase-len-travel15.json', 'w'), indent=1)
PY
FAILED=0
run() { local n=$1 cfg=$2 model=$3; "$B" --load "$cfg" --export-gcode "$model" --output "$OUT/$n.gcode" > "$OUT/$n.log" 2>&1
  local rc=$?; echo "== $n rc=$rc"; [ $rc = 0 ] || FAILED=1; }
run bottle-vase-len "$IN/vase-len.json" "$IN/bottle130.stl"
run bottle-vase-fw "$IN/vase-fw.json" "$IN/bottle130.stl"
run bottle-vase-len-travel15 "$OUT/vase-len-travel15.json" "$IN/bottle130.stl"
run cube-vase-len "$IN/vase-len.json" "$OUT/cube.stl"
run cube-vase-fw "$IN/vase-fw.json" "$OUT/cube.stl"
exit $FAILED
