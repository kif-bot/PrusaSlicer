#!/usr/bin/env bash
# usage: DEPS=<dependencies prefix> corpus3.sh <input-dir>
# Run in a clone of the repository with a clean working tree. Builds the slicer at three commits
# and slices the E14 corpus with each, into <input-dir>/c3-<state>.
# <input-dir> holds what evidence/127/corpus.sh reads:
#   corpus.sh                     evidence/127/corpus.sh
#   acp126.stl, bottle130.stl     the models of #126 and #130, converted with evidence/126/tostl.py
#   holder128.3mf                 the project of #128
#   vase-len.json                 the #130 profile: the reporter's project saved with --save to
#                                 JSON (0.8 mm retraction, 80 % before wipe, wipe on, spiral vase)
# and ebal.py of this directory.
set -u
IN=$(cd "$1" && pwd)
B=build-e14
STATES=("base 5119c68ae8" "130 df0327b8f0" "head adf683c289")
python3 - "$IN" <<'PY'
import json, sys
for name, extra, wipe in (('vase-extra', 0.2, None), ('vase-extra-neg', -0.1, None), ('vase-wipe0-extra', 0.2, 0.0)):
    d = json.load(open(sys.argv[1] + '/vase-len.json'))
    ps, ts = d['configuration']['print_settings'], d['configuration']['toolprint_settings']
    ps['retract_restart_extra'] = extra; ts['retract_restart_extra'] = [extra] * len(ts['retract_restart_extra'])
    if wipe is not None:
        ps['retract_before_wipe']['value'] = wipe
        for v in ts['retract_before_wipe']: v['value'] = wipe
    json.dump(d, open('%s/%s.json' % (sys.argv[1], name), 'w'), indent=1)
PY
slice() { O=$IN/c3-$1; rm -rf "$O"; bash "$IN/corpus.sh" "$B" "$O" | tr '\n' ' '; echo
  L=$B/src/slic3r-app-launcher/slic3r-app-launcher
  for v in vase-extra vase-extra-neg vase-wipe0-extra; do
    HOME=$O/home "$L" --load "$IN/$v.json" --export-gcode "$IN/bottle130.stl" --output "$O/$v.gcode" > "$O/$v.log" 2>&1
    echo "$v rc=$?"
  done
  python3 "$IN/ebal.py" "$O"/*.gcode > "$O/ebalance.txt"; }
for s in "${STATES[@]}"; do
  set -- $s
  git checkout -q "$2" || exit 1
  cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$DEPS" > "$B.conf.log" 2>&1
  cmake --build "$B" -j8 --target slic3r-app-launcher > "$B.$1.log" 2>&1; echo "BUILD_$1=$?"
  slice "$1"
done
for s in "${STATES[@]}"; do set -- $s; echo "##### $1"; cat "$IN/c3-$1/ebalance.txt"; done
