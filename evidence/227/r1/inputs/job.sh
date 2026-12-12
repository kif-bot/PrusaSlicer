#!/bin/bash
# #227 review round 1: red (r0 5c92cb4610 sources + the B1 reproducer written for r0) -> green
# (head) -> full ctest. Run from the workdir root.
set -u
B=build
O=evidence-227-r1/out
mkdir -p "$O"
rm -f "$O"/*.log "$O"/*.txt
xargs touch -c < evidence-227-r1/touch.txt

B1="A printer favorite of an older version unstarred in one configuration stays in the others"
WIZARD="AppSettingsAdvanced: the welcome wizard makes a printer a favorite in its configuration"
PIN="AppSettingsAdvanced: a change by an older version which the printer favorites miss"
shared_tests() { find $B -name slic3r-shared-tests -type f -perm -u+x | head -1; }
run() {  # $1 = log name, $2.. = catch2 args
    local name=$1; shift
    local T; T=$(shared_tests)
    ( cd src/slic3r-shared && "$OLDPWD/$T" "$@" ) > "$O/$name.log" 2>&1
    echo "exit=$? : $name : $*" | tee -a "$O/summary.txt"
}

echo "== RED: r0 sources of the files changed in round 1"
mkdir -p evidence-227-r1/head
while read -r f; do
    mkdir -p "evidence-227-r1/head/$(dirname "$f")"
    cp "$f" "evidence-227-r1/head/$f"
    cp "evidence-227-r1/r0/$f" "$f"
    touch "$f"
done < evidence-227-r1/mine.txt
grep -c printer_preset_config_ids src/slic3r-shared/src/Slic3r/App/LogicalPrinterSettingsButton.cpp
cmake --build $B -j8 --target slic3r-shared-tests > "$O/build-red.log" 2>&1 || { echo "red build failed"; tail -60 "$O/build-red.log"; exit 1; }
run red-b1 "$B1"

echo "== GREEN: head"
while read -r f; do cp "evidence-227-r1/head/$f" "$f"; touch "$f"; done < evidence-227-r1/mine.txt
grep -c printer_preset_config_ids src/slic3r-shared/src/Slic3r/App/LogicalPrinterSettingsButton.cpp
cmake --build $B -j8 > "$O/build-green.log" 2>&1 || { echo "green build failed"; tail -80 "$O/build-green.log"; exit 1; }
run green-b1 "$B1"
run green-wizard "$WIZARD"
run green-pin "$PIN"
run green-favorite-printer-config "[FavoritePrinterConfig]"
run green-appsettingsadvanced "AppSettingsAdvanced:*"
run green-persistence "[AppConfig][Persistence]"

echo "== FULL CTEST"
ctest --test-dir $B -j4 --output-on-failure > "$O/ctest.log" 2>&1; echo "ctest exit=$?" | tee -a "$O/summary.txt"
tail -n 25 "$O/ctest.log"
cat "$O/summary.txt"
