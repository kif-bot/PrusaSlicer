#!/bin/bash
# 2.9.7: run from a folder holding src297/ (= `git archive version_2.9.7`) and e33/ (this folder).
# Dependencies that the 3.0 bundle lacks (Boost with Log, TBB, Blosc, OpenEXR, OpenVDB 8, ...) are
# built once from 2.9.7's own deps/ into /deps297; the build tree goes to
# /build297. GUI, tests and STEP are off: only the CLI is needed.
set -u
JOBS=${JOBS:-8}
# src297/build-utils is required; if a copy tool skipped paths named build*, restore it from
# an archive made beforehand with `tar czf e33/bu297.tgz -C src297 build-utils`
[ -d src297/build-utils ] || tar xzf e33/bu297.tgz -C src297
# CMake 4 refuses projects declaring cmake_minimum_required < 3.5 (Blosc and other 2.9.7 deps)
export CMAKE_POLICY_VERSION_MINIMUM=3.5
# 2.9.7 needs GLEW at configure time even with SLIC3R_GUI=OFF, so it stays in the deps set.
if [ ! -f /deps297/.done ] || [ ! -f /deps297/destdir/usr/local/include/GL/glew.h ]; then
  cmake -S src297/deps -B /deps297/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DDESTDIR=/deps297/destdir \
    -DDEP_WX_GTK3=ON "-DPrusaSlicer_deps_PACKAGE_EXCLUDES=wxWidgets;OCCT;OpenCSG" > e33/deps_cfg.log 2>&1 \
    && cmake --build /deps297/build -j"$JOBS" > e33/deps_build.log 2>&1 && touch /deps297/.done \
    || { echo "deps failed"; tail -80 e33/deps_build.log e33/deps_cfg.log 2>/dev/null; exit 1; }
fi
cmake -S src297 -B /build297 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/deps297/destdir/usr/local \
  -DSLIC3R_GUI=OFF -DSLIC3R_BUILD_TESTS=OFF -DSLIC3R_PCH=OFF -DSLIC3R_STATIC=ON -DSLIC3R_ENABLE_FORMAT_STEP=OFF > e33/cfg297.log 2>&1 \
  && cmake --build /build297 -j"$JOBS" --target PrusaSlicer > e33/build297.log 2>&1 \
  || { echo "2.9.7 build failed"; tail -80 e33/build297.log e33/cfg297.log 2>/dev/null; exit 1; }
P=$(ls /build297/src/prusa-slicer 2>/dev/null || ls /build297/src/PrusaSlicer)
cd e33
INI=../src297/resources/profiles/PrusaResearch.ini
bash scripts/run297.sh "$P" "$INI"
cp -n models280/*.stl models/
CASES=scripts/cases280.txt bash scripts/run297.sh "$P" "$INI"
CASES=scripts/cases297_bigbed.txt bash scripts/run297.sh "$P" "$INI"
echo "==> build297 done"
