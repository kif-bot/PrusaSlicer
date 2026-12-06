#!/bin/bash
# Builds RaceCheck.cpp with the compile and link flags of the slic3r-biz-algorithms-tests target.
# Usage: make-harness.sh BUILD_DIR OUTPUT   (a configured Ninja build tree)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$HERE/RaceCheck.cpp
OUT=$(realpath -m "$2")
OBJ=$OUT.o
cd "$1"
CC=$(ninja -t commands slic3r-biz-algorithms-tests | grep -m1 'MirrorAxesTests.cpp.o -c')
LINK=$(ninja -t commands slic3r-biz-algorithms-tests | tail -1)
CC=$(echo "$CC" | sed -E "s# -o [^ ]*MirrorAxesTests.cpp.o# -o $OBJ#; s# -c [^ ]*MirrorAxesTests.cpp# -c $SRC#; s# -MD -MT [^ ]* -MF [^ ]*##")
eval "$CC"
LINK=$(echo "$LINK" | sed -E "s#[^ ]*test/Slic3r/Biz/Algorithms/[A-Za-z]*\.cpp\.o##g; s# -o [^ ]*slic3r-biz-algorithms-tests# $OBJ -o $OUT#")
eval "$LINK"
