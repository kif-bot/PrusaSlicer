#!/bin/sh
# Builds the 2.9.7 comparison driver. Run in a directory holding:
#   src297/        `git archive version_2.9.7` of PrusaSlicer
#   seqdriver297/  this directory's driver sources
# DEPS: a CMake prefix with the dependencies (Z3 4.15.1, CGAL, Qhull and NLopt are the same
# versions 2.9.7 pins). The 3.0 bundle lacks Boost.Log and OpenVDB 8, so Boost, TBB, Blosc, OpenEXR
# and OpenVDB were built from version_2.9.7's own deps/ into a separate prefix, given first in DEPS;
# FIRST_INCLUDE=<that prefix>/include makes its headers win over the bundle's newer ones: they are
# linked into a separate directory passed with -I (GCC ignores -I for a directory that is also an
# -isystem one).
set -e
DEPS=${DEPS:?set DEPS to the dependency prefix}
JOBS=${JOBS:-12}
if [ -n "${FIRST_INCLUDE:-}" ]; then
  rm -rf first-include && mkdir first-include
  for d in "$FIRST_INCLUDE"/*; do ln -s "$d" first-include/; done
  FIRST_INCLUDE=$PWD/first-include
fi
rm -rf src297/seqdriver
cp -r seqdriver297 src297/seqdriver
grep -q 'add_subdirectory(seqdriver)' src297/CMakeLists.txt || echo 'add_subdirectory(seqdriver)' >> src297/CMakeLists.txt
cmake -S src297 -B build297 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS" \
  -DSLIC3R_GUI=OFF -DSLIC3R_BUILD_TESTS=OFF -DSLIC3R_PCH=OFF -DSLIC3R_STATIC=ON \
  -DSLIC3R_ENABLE_FORMAT_STEP=OFF ${FIRST_INCLUDE:+"-DCMAKE_CXX_FLAGS=-I$FIRST_INCLUDE"}
cmake --build build297 --target seqdriver -j"$JOBS"
