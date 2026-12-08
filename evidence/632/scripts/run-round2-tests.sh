#!/bin/sh
# Builds the head of PR #649 and runs the full ctest twice: with the offscreen OpenGL context
# required, and with no EGL driver (the tests which need a context are skipped).
# DEPS_PREFIX: the install prefix of the PrusaSlicer dependencies.
CFG='-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$DEPS_PREFIX -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache'
cmake -S . -B build-prusaslicer3-u26 $CFG > cfg.log 2>&1 || { echo DONE_EXIT=cfg >> build.log; exit 1; }
cmake --build build-prusaslicer3-u26 -j12 > build.log 2>&1; echo DONE_EXIT=$? >> build.log
cd build-prusaslicer3-u26 || exit 1
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest -j6 --timeout 1800 > ../ctest-gl.log 2>&1; echo DONE_EXIT=$? >> ../ctest-gl.log
mkdir -p ../no-egl-vendors
__EGL_VENDOR_LIBRARY_DIRS="$(cd ../no-egl-vendors && pwd)" __EGL_VENDOR_LIBRARY_FILENAMES= ctest -j6 --timeout 1800 > ../ctest-noegl.log 2>&1; echo DONE_EXIT=$? >> ../ctest-noegl.log
