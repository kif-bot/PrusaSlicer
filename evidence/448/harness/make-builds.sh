#!/bin/bash
# Release and ThreadSanitizer builds of the slic3r-biz-algorithms tests plus the harness.
# Usage (from the source root): DEPS=... TBB_SRC=... make-builds.sh JOBS
set -ex
J=$1
EV=$(cd "$(dirname "$0")" && pwd)
DEPS=${DEPS:?set DEPS to the install prefix of the dependency bundle}
TBB_SRC=${TBB_SRC:?set TBB_SRC to the oneTBB 2021.12.0 sources of the dependency bundle}
# Release
cmake -S . -B build-rel -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$DEPS > /dev/null
cmake --build build-rel -j$J --target slic3r-biz-algorithms-tests
"$EV/make-harness.sh" build-rel "$EV/race-rel"
# oneTBB with ThreadSanitizer, from the same sources as the dependency bundle
TSAN="-fsanitize=thread -g -O1"
if [ ! -f tsan-tbb/lib/libtbbmalloc.a ]; then
  cmake -S "$TBB_SRC" -B build-tsan-tbb -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DBUILD_SHARED_LIBS=OFF -DTBB_TEST=OFF -DTBB_EXAMPLES=OFF -DTBB_STRICT=OFF -DTBBMALLOC_BUILD=ON -DTBBMALLOC_PROXY_BUILD=OFF \
    -DCMAKE_CXX_FLAGS="$TSAN" -DCMAKE_C_FLAGS="$TSAN" -DCMAKE_INSTALL_PREFIX=$PWD/tsan-tbb > /dev/null
  cmake --build build-tsan-tbb -j$J --target install > /dev/null
fi
TBBDIR=$(dirname $(find $PWD/tsan-tbb -name TBBConfig.cmake | head -1))
cmake -S . -B build-tsan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_PREFIX_PATH="$PWD/tsan-tbb;$DEPS" \
  -DTBB_DIR=$TBBDIR -DCMAKE_CXX_FLAGS="$TSAN" -DCMAKE_C_FLAGS="$TSAN" \
  -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=thread -DCMAKE_SHARED_LINKER_FLAGS=-fsanitize=thread > /dev/null
grep -E '^TBB_DIR' build-tsan/CMakeCache.txt
cmake --build build-tsan -j$J --target slic3r-biz-algorithms-tests
"$EV/make-harness.sh" build-tsan "$EV/race-tsan"
echo '==> Done.'
