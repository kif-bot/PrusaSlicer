#!/bin/bash
# #918: build, the favorite tests, full ctest, then the printer list under Xvfb. Run from the
# workdir root.
set -u
B=build
O=evidence-918/out
mkdir -p "$O"
rm -rf "$O"/*
xargs touch -c < evidence-918/touch.txt
grep -c printer_favorite_of src/slic3r-shared/src/Slic3r/Biz/Preset/PresetInteractor.cpp
grep -c PrinterFavoriteStar src/slic3r-shared/src/Slic3r/App/PhysicalPrinterSettingsButton.cpp

shared_tests() { find $B -name slic3r-shared-tests -type f -perm -u+x | head -1; }
run() {  # $1 = log name, $2.. = catch2 args
    local name=$1; shift
    local T; T=$(shared_tests)
    ( cd src/slic3r-shared && "$OLDPWD/$T" "$@" ) > "$O/$name.log" 2>&1
    echo "exit=$? : $name : $*" | tee -a "$O/summary.txt"
}

cmake --build $B -j8 > "$O/build.log" 2>&1 || { echo "build failed"; tail -n 80 "$O/build.log"; exit 1; }
run star "[PrinterFavoriteStar]"
run favorite-printer-config "[FavoritePrinterConfig]"
run delete-user-preset "[DeleteUserPreset]"
run appsettingsadvanced "AppSettingsAdvanced*"
run preset-interactor "[PresetInteractor]"
run persistence "[AppConfig][Persistence]"

ctest --test-dir $B -j4 --output-on-failure > "$O/ctest.log" 2>&1; echo "ctest exit=$?" | tee -a "$O/summary.txt"
tail -n 25 "$O/ctest.log"

echo "== GUI"
bash evidence-918/gui/run.sh "$B" "$O/gui" 2>&1 | tee "$O/gui-summary.txt"
cat "$O/summary.txt"
