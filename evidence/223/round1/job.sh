#!/bin/bash
# Round 1 of #223: the new tests with the omit filter removed (as on bc118b9672), then the head.
set -u
B=build
O=evidence-223r1
F=src/slic3r-shared/src/Slic3r/Biz/Preset/IO/PresetSaver.cpp
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<deps prefix> > $O/configure.log 2>&1 || { echo configure failed; exit 1; }
cp $F $O/PresetSaver.cpp.orig
python3 -B - $F <<'PY'
import sys, re
p = sys.argv[1]; s = open(p).read()
s2 = re.sub(r'    std::erase_if\(\n        keys,\n.*?\n    \);\n', '', s, count=1, flags=re.S)
assert s2 != s
open(p, 'w').write(s2)
PY
cmake --build $B -j8 > $O/build-old.log 2>&1; echo build-old-exit $?
T=$B/src/slic3r-shared/slic3r-shared-tests
$T "[PresetSaver]" > $O/old-saver-tests.txt 2>&1; echo old-saver-exit $?
$T "A disabled override*" > $O/old-interactor-tests.txt 2>&1; echo old-interactor-exit $?
cp $O/PresetSaver.cpp.orig $F && touch $F
cmake --build $B -j8 > $O/build-head.log 2>&1; echo build-head-exit $?
grep -c erase_if $F
$T "[PresetSaver]" > $O/head-saver-tests.txt 2>&1; echo head-saver-exit $?
$T "A disabled override*" > $O/head-interactor-tests.txt 2>&1; echo head-interactor-exit $?
$T "[legacy_preset_import]" > $O/head-importer.txt 2>&1; echo head-importer-exit $?
ctest --test-dir $B -j4 --output-on-failure > $O/head-ctest.log 2>&1; echo ctest-exit $?
tail -5 $O/head-ctest.log
