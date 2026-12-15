#!/bin/bash
# #965 build and checks. Run from the workdir root (the 3.0 tree at the fix head) with the named
# build cache at /build, the 2.9.7 build cache at /build297 (read only: the binary is copied).
# The build environment has no git, so the two states are file sets prepared from the branch:
#   e965/base/  master's version of each file of e965/files.txt, with the CLI test file of the fix
#               head (it compiles against master; the unit test of the new helper does not);
#   e965/head/  the version of the fix head.
# 1. base: build the CLI tests and the CLI, run the new CLI test cases one by one, run the issue cases.
# 2. head: build everything, run the new test cases one by one, the full ctest (-j4), the issue cases.
# 3. 2.9.7: the same issue cases.
set -u
JOBS=${JOBS:-8}; PREFIX=${PREFIX:?deps prefix}
B=/build; O=e965/out; mkdir -p "$O/base" "$O/head"
HOME=$PWD/$O/home; mkdir -p "$HOME"; export HOME
put() {  # base|head
  while read -r f; do cp "e965/$1/$f" "$f"; touch "$f"; done < e965/files.txt
  while read -r f; do sha256sum "$f"; done < e965/files.txt | sed 's|  .*/|  |' > "$O/$1/files.sha256"
}
run_tests() {  # <state> <test binary> <list>
  local T; T=$(find $B -name "$2" -type f -perm -u+x | head -1)
  while read -r name; do
    timeout 900 "$T" "$name" --reporter compact > "$O/$1/test.log.tmp" 2>&1
    echo "exit $? | $2 | $name" >> "$O/$1/tests.txt"
    { echo "=== $2 | $name"; cat "$O/$1/test.log.tmp"; } >> "$O/$1/tests.log"
  done < "$3"
  rm -f "$O/$1/test.log.tmp"
}
python3 -B e965/cube.py e965/cube.stl
nproc > "$O/nproc.txt"

put base
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PREFIX" -DSLIC3R_BUILD_TESTS=ON > "$O/cfg.log" 2>&1 || { echo "configure failed"; tail -50 "$O/cfg.log"; exit 1; }
grep -E '^CMAKE_BUILD_TYPE' $B/CMakeCache.txt > "$O/build_type.txt"
cmake --build $B -j"$JOBS" --target slic3r-app-cli-tests slic3r-app-launcher > "$O/base/build.log" 2>&1 || { echo "base build failed"; grep -B2 -A12 -m3 'error' "$O/base/build.log" | head -80; exit 1; }
run_tests base slic3r-app-cli-tests e965/cli_tests.txt
(cd e965 && bash repro30.sh $B/src/slic3r-app-launcher/slic3r-app-launcher out/base/repro) > "$O/base/repro.log" 2>&1
echo "==> base done"

put head
cmake --build $B -j"$JOBS" > "$O/head/build.log" 2>&1 || { echo "head build failed"; grep -B2 -A12 -m3 'error' "$O/head/build.log" | head -80; exit 1; }
run_tests head slic3r-app-cli-tests e965/cli_tests.txt
run_tests head slic3r-shared-tests e965/shared_tests.txt
(cd $B && SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 timeout 7200 ctest -j4 --timeout 1800 --output-on-failure) > "$O/head/ctest.log" 2>&1
echo "ctest exit $?" >> "$O/head/ctest.log"
(cd e965 && bash repro30.sh $B/src/slic3r-app-launcher/slic3r-app-launcher out/head/repro) > "$O/head/repro.log" 2>&1
echo "==> head done"

mkdir -p e965/bin297/src
cp "$(ls /build297/src/prusa-slicer 2>/dev/null || ls /build297/src/PrusaSlicer)" e965/bin297/src/prusa-slicer
ln -sfn ../res297/resources e965/bin297/resources
(cd e965 && bash repro297.sh "$PWD/bin297/src/prusa-slicer" PrusaResearch297.ini out/297) > "$O/297.log" 2>&1
echo "==> job965 done"
