#!/bin/bash
# Review round 1 fixes: build, [SpeedModifier] x3, ctest -j4, mutations (the gate slices ran with corpus.sh).
cd "$(dirname "$0")/.."
P=${DEPS_PREFIX:?set to the dependencies prefix}
B=build-prusaslicer3-u26; E=evidence-166
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$P -DCMAKE_JOB_POOLS=link=2 -DCMAKE_JOB_POOL_LINK=link > $E/cmake7.log 2>&1 || { echo "cmake failed"; tail -20 $E/cmake7.log; exit 1; }
cmake --build $B -j6 > $E/build7.log 2>&1 || { echo "build failed"; grep -E "error" $E/build6.log | head -40; exit 1; }
echo "==> head built"
T=$B/tests/fff_print/fff_print_tests
for i in 1 2 3; do echo "==> run $i"; $T "[SpeedModifier]" 2>&1 | grep -v "^/" | tail -4; done > $E/test-head7.txt
$T "[SpeedModifier]" --list-tests > $E/test-list7.txt 2>&1
cat $E/test-head7.txt; grep -c "^  [A-Z]" $E/test-list7.txt
Xvfb :97 -screen 0 1280x1024x24 >/dev/null 2>&1 &
XP=$!
export DISPLAY=:97 LIBGL_ALWAYS_SOFTWARE=1
ctest --test-dir $B -j4 --output-on-failure > $E/ctest7.log 2>&1
echo "ctest rc=$?"
kill $XP
grep -E "tests passed|tests failed|Failed|\*\*\*" $E/ctest7.log | head -40
# Mutations: each one reverts a part of the fix, the named tests have to fail; then the file is restored.
run_tests() { for n in "$@"; do echo "### $n"; $T "$n" -r compact 2>&1 | grep -v "^/" | grep -vE "^\s*$" | tail -12; done; }
mutate() { python3 - "$1" "$2" "$3" <<'PY'
import sys
p, old, new = sys.argv[1:]
s = open(p).read()
for o, n in zip(old.split('@@'), new.split('@@')):
    assert s.count(o) == 1, o
    s = s.replace(o, n)
open(p, 'w').write(s)
PY
}
mutation() { # title file old new tests...
  title=$1; f=$2; old=$3; new=$4; shift 4
  echo "==> mutation: $title"
  cp "$f" $E/mutated.orig
  mutate "$f" "$old" "$new" || { echo "mutation failed"; return; }
  cmake --build $B -j6 --target fff_print_tests > $E/build-mut5.log 2>&1 || { echo "build failed"; grep error $E/build-mut5.log | head; }
  run_tests "$@"
  cp $E/mutated.orig "$f"; touch "$f"; cmp $E/mutated.orig "$f" && echo "restored $f"
}
R=src/libslic3r/src/libslic3r
mutation "ironing_speed back in speed_type_options" $R/SpeedRegions.hpp '14> speed_type_options@@    "over_bridge_speed",
};' '15> speed_type_options@@    "over_bridge_speed",
    "ironing_speed",
};' "A modifier setting only the ironing speed does not split the extrusions"
mutation "over bridge flag only from the region storing the fills" $R/PrintObject.cpp 'if (!is_limited) {' 'if (false) {' "A speed modifier keeps its speed over bridges"
mutation "gap fills not split by speed regions" $R/Layer.cpp 'layerm_config->m_thin_fills.size(),' '0,' "A speed modifier keeps its gap fill speed"
mutation "no overhang data for walls tagged with a region with dynamic speeds" $R/PrintObject.cpp 'has_dynamic_speeds |= regions_with_dynamic_speeds.contains(' 'has_dynamic_speeds |= false && regions_with_dynamic_speeds.contains(' "Dynamic overhang speeds of a speed modifier"
mutation "B: a tagged small loop gets the small perimeter speed of the island" $R/GCode.cpp 'is_small_perimeter ? region_small_perimeter_speed(*region) : speed;' 'speed;' "A speed modifier keeps its small perimeter speed"
echo "==> reverted"
cmake --build $B -j6 --target fff_print_tests > $E/build-mut5.log 2>&1 || { echo "build failed"; exit 1; }
$T "[SpeedModifier]" 2>&1 | grep -v "^/" | tail -3
echo "==> All done."
