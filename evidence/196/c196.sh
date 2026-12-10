#!/bin/bash
# #196 corpus: the issue's project (XL 5T, only T0 used, wipe tower on, ASCII G-code) on head and base (= master ebdad07e7b GCode.cpp).
W=$PWD; B3=$W/build-prusaslicer3-u26/src/slic3r-app-launcher/slic3r-app-launcher
run() { O=$1; mkdir -p c196/$O/home; HOME=$W/c196/$O/home timeout 900 $B3 c196in/i196-ascii.3mf -g --output c196/$O/i196.gcode > c196/$O/i196.log 2>&1; echo "$O rc=$? $(wc -l < c196/$O/i196.gcode) lines"; }
touch src/libslic3r/src/libslic3r/GCode.cpp
cmake --build build-prusaslicer3-u26 --target slic3r-app-launcher -j8 > c196-bh.log 2>&1 || { echo HEAD_BUILD_FAIL; tail -5 c196-bh.log; exit 1; }
run head
cp GCode.cpp.base src/libslic3r/src/libslic3r/GCode.cpp
cmake --build build-prusaslicer3-u26 --target slic3r-app-launcher -j8 > c196-bb.log 2>&1 || { echo BASE_BUILD_FAIL; tail -5 c196-bb.log; }
run base
cp GCode.cpp.head src/libslic3r/src/libslic3r/GCode.cpp; touch src/libslic3r/src/libslic3r/GCode.cpp
diff c196/base/i196.gcode c196/head/i196.gcode > c196/i196.diff; echo "diff lines: $(wc -l < c196/i196.diff)"; head -c 3000 c196/i196.diff
