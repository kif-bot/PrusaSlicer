#!/bin/bash
# Round 1 of #650: focused tests (repeated), mutation checks of the new code, full ctest.
# Run from the source root; the build dir is "build".
set -u
OUT=evidence-650/out
mkdir -p "$OUT"
SRC=src/slic3r-shared/src/Slic3r/App/AppConfig.cpp
TESTS=build/src/slic3r-shared/slic3r-shared-tests
touch "$SRC" src/slic3r-shared/include/Slic3r/App/AppConfig.hpp \
    src/slic3r-shared/test/Slic3r/App/AppConfigConcurrentSaveTests.cpp
cp "$SRC" "$OUT/AppConfig.cpp.orig"

build_tests() { cmake --build build -j8 --target slic3r-shared-tests > "$OUT/build-$1.log" 2>&1; echo "build-$1 exit=$?"; }
restore() { cp "$OUT/AppConfig.cpp.orig" "$SRC"; touch "$SRC"; }

build_tests head
for i in $(seq 1 20); do "$TESTS" "[Recovery]" > "$OUT/recovery-run.log" 2>&1 || { echo "recovery run $i FAILED"; cp "$OUT/recovery-run.log" "$OUT/recovery-failed-$i.log"; }; done
tail -3 "$OUT/recovery-run.log"; cp "$OUT/recovery-run.log" "$OUT/recovery-tests.log"
for i in $(seq 1 5); do "$TESTS" "[AppConfig]" > "$OUT/appconfig-run.log" 2>&1 || echo "appconfig run $i FAILED"; done
tail -3 "$OUT/appconfig-run.log"; cp "$OUT/appconfig-run.log" "$OUT/appconfig-tests.log"

# Mutation 1: no copy fallback, the damaged file is always moved.
sed -i 's/keep(path, lock.has_value());/keep(path, true);/' "$SRC"; touch "$SRC"
grep -c 'keep(path, true);' "$SRC"
build_tests m1; "$TESTS" "[Recovery]" > "$OUT/mutation1-always-move.log" 2>&1; echo "m1 exit=$?"; tail -3 "$OUT/mutation1-always-move.log"
restore

# Mutation 2: the startup locks "<path>.lock" without following the link.
sed -i '0,/lock_path(target)/s//lock_path(path)/' "$SRC"; touch "$SRC"
grep -n 'lock_path(path)\|lock_path(target)' "$SRC"
build_tests m2; "$TESTS" "[Recovery]" > "$OUT/mutation2-no-link.log" 2>&1; echo "m2 exit=$?"; tail -3 "$OUT/mutation2-no-link.log"
restore

cmp "$SRC" "$OUT/AppConfig.cpp.orig" && echo restored
cmake --build build -j8 > "$OUT/build-all.log" 2>&1; echo "build-all exit=$?"
echo "SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=${SLIC3R_TEST_REQUIRE_OFFSCREEN_GL:-unset}"
ctest --test-dir build -j4 --output-on-failure > "$OUT/ctest.log" 2>&1; echo "ctest exit=$?"
tail -30 "$OUT/ctest.log"
