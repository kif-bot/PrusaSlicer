#!/bin/bash
# #952 check: which release-mode ASSERTs a malformed 3MF reaches in the 3.0 CLI.
# Run from the workdir root (the 3.0 tree at master), with the named build cache at /build.
# 1. Touch the sources listed in e33/scripts/touch952.txt so that the cached build (last built
#    with a job-only instrumentation of clipper.cpp) really recompiles them, then build the
#    launcher and record its hash and whether any instrumentation symbol is left.
# 2. Generate the tiny 3MFs (gen952.py) and run each through the CLI twice, each run bounded
#    (bounded.py: 120 s, 8 GB address space):
#      save:  --export-3mf  (load, then store: reaches the 3MF writer)
#      slice: -g            (load, then slice: reaches painting use)
# 3. Build and run the domain and shared test binaries as a baseline (ctest -j4).
set -u
JOBS=${JOBS:-8}
O=e33/out952; mkdir -p "$O/runs"
B=/build; L=$B/src/slic3r-app-launcher/slic3r-app-launcher
grep -E '^CMAKE_BUILD_TYPE' $B/CMakeCache.txt > "$O/build_type.txt" 2>&1
{ git log -1 --format='%H %s' 2>/dev/null || echo "no git"; } > "$O/source.txt"
[ -f "$L" ] && sha256sum "$L" | cut -c1-64 > "$O/launcher_before.sha256"
xargs touch < e33/scripts/touch952.txt
cmake --build $B --target slic3r-app-launcher -j"$JOBS" > "$O/build_launcher.log" 2>&1 || { echo "build failed"; tail -30 "$O/build_launcher.log"; exit 1; }
grep -cE '^\[[0-9]+/[0-9]+\] Building' "$O/build_launcher.log" > "$O/compiled_units.txt"
sha256sum "$L" | cut -c1-64 > "$O/launcher.sha256"
nm -C "$L" 2>/dev/null | grep -c 'prof279' > "$O/instrumentation_symbols.txt"
HOME=$PWD/$O/home; mkdir -p "$HOME"; export HOME
cd e33
OO=out952
python3 -B scripts/gen952.py models952
P=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
while IFS='|' read -r n exp; do
  for mode in save slice; do
    o=$OO/runs/$n.$mode
    if [ $mode = save ]; then act=(--export-3mf -o "$o.3mf"); else act=(-g --no-binary-gcode -o "$o.gcode"); fi
    python3 -B scripts/bounded.py "$n.$mode" 120 8 "$o.log" -- "$L" "${P[@]}" --dont-arrange "${act[@]}" "models952/$n.3mf" >> $OO/runs.jsonl
    [ -f "$o.3mf" ] && { unzip -l "$o.3mf" > "$o.3mf.list" 2>&1; rm -f "$o.3mf"; }
    [ -f "$o.gcode" ] && { echo "gcode bytes $(stat -c %s "$o.gcode")" > "$o.gcode.size"; rm -f "$o.gcode"; }
  done
done < models952/cases952.txt
python3 -B scripts/sum952.py $OO/runs.jsonl $OO/runs models952/cases952.txt > $OO/summary.jsonl
cd ..
cmake --build $B --target slic3r-domain-tests slic3r-shared-tests -j"$JOBS" > "$O/build_tests.log" 2>&1 || { echo "test build failed"; tail -30 "$O/build_tests.log"; }
(cd $B && timeout 3600 ctest -j4 -R '^slic3r-(domain|shared)-tests' --timeout 1800 --output-on-failure) > "$O/ctest.log" 2>&1
echo "ctest exit $?" >> "$O/ctest.log"
echo "==> job_952 done"
