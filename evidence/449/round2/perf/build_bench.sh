#!/bin/bash
# Builds FaceNeighborsBench.cpp with the compile and link flags of the slic3r-biz-algorithms-tests target.
# Usage: build_bench.sh BUILD_DIR   (a configured Ninja build tree); the binary is written next to this script.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$HERE/FaceNeighborsBench.cpp
OBJ=$HERE/bench.o
cd "$1"
CC=$(ninja -t commands slic3r-biz-algorithms-tests | grep -m1 'MirrorAxesTests.cpp.o -c')
LINK=$(ninja -t commands slic3r-biz-algorithms-tests | tail -1)
CC=$(echo "$CC" | sed -E "s# -o [^ ]*MirrorAxesTests.cpp.o# -o $OBJ#; s# -c [^ ]*MirrorAxesTests.cpp# -c $SRC#; s# -MD -MT [^ ]* -MF [^ ]*##")
eval "$CC"
LINK=$(echo "$LINK" | sed -E "s#[^ ]*test/Slic3r/Biz/Algorithms/[A-Za-z]*\.cpp\.o##g; s# -o [^ ]*slic3r-biz-algorithms-tests# $OBJ -o $HERE/bench#")
eval "$LINK"
# run: ./bench "[.bench]"
