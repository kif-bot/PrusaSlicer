#!/bin/bash
# GUI before/after for #216. "before": the five changed source files as on master, rest unchanged.
# "after": the head. Usage (workdir root): evidence-216/before-after.sh <build dir>
set -o pipefail
B=$1; E=evidence-216
swap() { (cd $E/$1 && find . -type f) | while read f; do cp "$E/$1/$f" "$f"; touch "$f"; done; }
grep -q 'set_selected_index(static_cast<size_t>(sheet_index))' src/slic3r-shared/src/Slic3r/App/PhysicalPrinterForm.cpp || { echo "head not synced"; exit 3; }
swap master-src
grep -c 'config.hw_config->sheet.id == selected_sheet_def.id' src/slic3r-shared/src/Slic3r/App/PhysicalPrinterForm.cpp
cmake --build $B -j8 --target slic3r-app-launcher 2>&1 | tail -1 || exit 1
BUILD=$B CMDDIR=$E/cmd-before RUN=before $E/gui-session.sh $E/data-before
swap head-src
grep -c 'set_selected_index(static_cast<size_t>(sheet_index))' src/slic3r-shared/src/Slic3r/App/PhysicalPrinterForm.cpp
cmake --build $B -j8 2>&1 | tail -1 || exit 1
BUILD=$B CMDDIR=$E/cmd-after2 RUN=after $E/gui-session.sh $E/data-after3
for d in cmd-before cmd-after2; do echo "== $d"; cat $E/$d/1*.out $E/$d/2*.out | grep -v '^{"frame'; done
