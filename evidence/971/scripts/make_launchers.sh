#!/bin/bash
# #971 (make_launchers.sh): build the command line of master, keep its launcher, then build the prototype in the same
# tree (one changed file, touched) and keep that launcher too. Run from the source root.
# The prototype file is e971/proto/CLIApp.cpp; the build dir is /cache/build.
# DEPS_PREFIX: the install prefix of the dependency bundle (deps/).
set -eu
: "${DEPS_PREFIX:?set DEPS_PREFIX to the dependency bundle prefix}"
B=/cache/build
F=src/slic3r-app-cli/src/Slic3r/App/CLI/CLIApp.cpp
J=${JOBS:-8}
echo "== configure"
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" > e971/configure.log 2>&1
echo "== build master"
cp e971/master/CLIApp.cpp $F && touch $F
cmake --build $B --target slic3r-app-launcher -j$J > e971/build-master.log 2>&1 || { tail -40 e971/build-master.log; exit 1; }
L=$B/src/slic3r-app-launcher/slic3r-app-launcher
cp -f $L $L.master
sha256sum $L.master
echo "== build prototype"
cp e971/proto/CLIApp.cpp $F && touch $F
cmake --build $B --target slic3r-app-launcher -j$J > e971/build-proto.log 2>&1 || { tail -40 e971/build-proto.log; exit 1; }
cp -f $L $L.proto
sha256sum $L.proto
strings $L.proto | grep -c LP_NUM_THREADS || true
strings $L.master | grep -c LP_NUM_THREADS || true
echo "== restore master source"
cp e971/master/CLIApp.cpp $F && touch $F
ldd $L.master | grep -c 'slic3r' || true
echo "==> Done."
