# Builds the slicer at three states and slices the E14 corpus with each.
B=build-e14
IN=ev14
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<dependencies> > $B.conf.log 2>&1; echo CONF=$?
python3 - <<'PY'
import json
for name, extra, wipe in (('vase-extra', 0.2, None), ('vase-extra-neg', -0.1, None), ('vase-wipe0-extra', 0.2, 0.0)):
    d = json.load(open('ev14/vase-len.json'))
    ps, ts = d['configuration']['print_settings'], d['configuration']['toolprint_settings']
    ps['retract_restart_extra'] = extra; ts['retract_restart_extra'] = [extra] * len(ts['retract_restart_extra'])
    if wipe is not None:
        ps['retract_before_wipe']['value'] = wipe
        for v in ts['retract_before_wipe']: v['value'] = wipe
    json.dump(d, open('ev14/%s.json' % name, 'w'), indent=1)
PY
slice() { O=$IN/c3-$1; rm -rf $O; bash $IN/corpus.sh $B $O | tr '\n' ' '; echo
  L=$B/src/slic3r-app-launcher/slic3r-app-launcher
  for v in vase-extra vase-extra-neg vase-wipe0-extra; do HOME=$PWD/$O/home $L --load $IN/$v.json --export-gcode $IN/bottle130.stl --output $O/$v.gcode > $O/$v.log 2>&1; echo "$v rc=$?"; done
  python3 .ihjobs/ebal.py $O/*.gcode > $O/ebalance.txt; }
build() { cmake --build $B -j10 --target slic3r-app-launcher > $B.$1.log 2>&1; echo "BUILD_$1=$?"; }
build head; slice head
# The reverse patches of the two fixes (git diff -R) are applied here to build the states "130" and "base".
patch -p1 < /tmp/r127.patch > /dev/null; build 130; slice 130
patch -p1 < /tmp/r130.patch > /dev/null; build base; slice base
patch -R -p1 < /tmp/r130.patch > /dev/null; patch -R -p1 < /tmp/r127.patch > /dev/null; echo RESTORED=$?
for s in base 130 head; do echo "##### $s"; cat $IN/c3-$s/ebalance.txt; done
