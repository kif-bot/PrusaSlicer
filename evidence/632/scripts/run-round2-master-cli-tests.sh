#!/bin/sh
# Master with only the new test main(): builds and runs the CLI tests, with the offscreen OpenGL
# context required.
# DEPS_PREFIX: the install prefix of the PrusaSlicer dependencies.
CFG='-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$DEPS_PREFIX -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache'
cmake -S . -B build-prusaslicer3-u26 $CFG > cfg.log 2>&1 || { echo DONE_EXIT=cfg >> build.log; exit 1; }
cmake --build build-prusaslicer3-u26 -j12 --target slic3r-app-cli-tests > build.log 2>&1; echo DONE_EXIT=$? >> build.log
cd build-prusaslicer3-u26 || exit 1
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest -R slic3r-app-cli-tests --output-on-failure --timeout 1800 > ../ctest-cli.log 2>&1; echo DONE_EXIT=$? >> ../ctest-cli.log
