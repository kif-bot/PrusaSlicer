#!/bin/bash
# Mutation check of "A small perimeter of a speed modifier is not faster than the walls of the modifier".
cd "$(dirname "$0")/.."
B=build-prusaslicer3-u26; F=src/libslic3r/src/libslic3r/GCode.cpp; T=$B/tests/fff_print/fff_print_tests
cp $F evidence-166/GCode.cpp.orig
t() {
  for n in "A small perimeter of a speed modifier is not faster than the walls of the modifier" "A speed modifier keeps its small perimeter speed"; do
    echo "### $n"; $T "$n" 2>&1 | grep -v "^/" | grep -E "CHECK|REQUIRE|expansion|^  [0-9a-z]|passed|failed" | head -30
  done
}
mutate() { python3 - "$F" "$1" "$2" <<'PY'
import sys
p, old, new = sys.argv[1:]
s = open(p).read(); assert s.count(old) == 1, old; open(p, 'w').write(s.replace(old, new))
PY
}
echo "==> mutation A: a tagged path is printed with the config of the island, not of its region"
mutate 'this->speed_region_config(*region),' 'config,'
grep -n -A1 "path_speed =" $F | head -3
cmake --build $B -j6 --target fff_print_tests > evidence-166/build-mut.log 2>&1 || { echo "build failed"; grep error evidence-166/build-mut.log | head; }
t
cp evidence-166/GCode.cpp.orig $F; touch $F
echo "==> mutation B: a tagged small loop gets the small perimeter speed of the island, not of its region"
mutate 'is_small_perimeter ? region_small_perimeter_speed(*region) : speed;' 'speed;'
cmake --build $B -j6 --target fff_print_tests > evidence-166/build-mut.log 2>&1 || { echo "build failed"; grep error evidence-166/build-mut.log | head; }
t
echo "==> reverted"
cp evidence-166/GCode.cpp.orig $F; touch $F
cmake --build $B -j6 > evidence-166/build-mut.log 2>&1 || { echo "build failed"; exit 1; }
cmp evidence-166/GCode.cpp.orig $F && echo "GCode.cpp restored"
t
echo "==> All done."
