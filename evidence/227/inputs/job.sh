#!/bin/bash
# #227: red (master bed1d7bd2c sources of the changed files + the reproducer adapted to master's
# toggle) -> green (head) -> full ctest. Run from the workdir root.
set -u
B=build
O=evidence-227/out
mkdir -p "$O"
rm -f "$O"/*.log "$O"/*.txt
xargs touch -c < evidence-227/touch.txt

REPRO="AppSettingsAdvanced: a printer favorite is one of its printer configurations"
shared_tests() { find $B -name slic3r-shared-tests -type f -perm -u+x | head -1; }
run() {  # $1 = log name, $2.. = catch2 args
    local name=$1; shift
    local T; T=$(shared_tests)
    ( cd src/slic3r-shared && "$OLDPWD/$T" "$@" ) > "$O/$name.log" 2>&1
    echo "exit=$? : $name : $*" | tee -a "$O/summary.txt"
}

echo "== RED: master sources of the changed files"
mkdir -p evidence-227/head
while read -r f; do
    mkdir -p "evidence-227/head/$(dirname "$f")"
    cp "$f" "evidence-227/head/$f"
    cp "evidence-227/master/$f" "$f"
    touch "$f"
done < evidence-227/mine.txt
grep -c printer_favorite_configs src/slic3r-shared/src/Slic3r/App/AppSettingsAdvanced.cpp
cmake --build $B -j8 --target slic3r-shared-tests > "$O/build-red.log" 2>&1 || { echo "red build failed"; tail -60 "$O/build-red.log"; exit 1; }
run red-repro "$REPRO"

echo "== GREEN: head"
while read -r f; do cp "evidence-227/head/$f" "$f"; touch "$f"; done < evidence-227/mine.txt
grep -c printer_favorite_configs src/slic3r-shared/src/Slic3r/App/AppSettingsAdvanced.cpp
cmake --build $B -j8 > "$O/build-green.log" 2>&1 || { echo "green build failed"; tail -80 "$O/build-green.log"; exit 1; }
run green-repro "$REPRO"
run green-appsettingsadvanced "AppSettingsAdvanced:*"
run green-persistence "[AppConfig][Persistence]"

echo "== FULL CTEST"
ctest --test-dir $B -j4 --output-on-failure > "$O/ctest.log" 2>&1; echo "ctest exit=$?" | tee -a "$O/summary.txt"
tail -25 "$O/ctest.log"
cat "$O/summary.txt"
