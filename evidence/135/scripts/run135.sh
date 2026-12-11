#!/bin/bash
# The overhanging tails of open Arachne lines: build, tests and slices, master against the fix.
# Run from the root of the source tree of the fix head, with 8 CPUs. DEPS_PREFIX is the prefix of the dependency bundle.
# Stages log to t135/logs/<stage>.log and t135/logs/summary.txt; slices go to t135/out/{master,fix}/<case>/.
# RESUME=1 reuses a finished build: no reconfigure, the build is an incremental no-op, the summary is kept.
set -u
ROOT=$PWD; T=$ROOT/t135; LOG=$T/logs; OUT=$T/out; B=${B:-$ROOT/build} # B: a build dir in a named cache outlives the workdir
LIB=$ROOT/src/libslic3r/src/libslic3r
FILES="PerimeterGenerator.cpp PerimeterGenerator.hpp StepsInvalidation.cpp"
TEST=$B/tests/fff_print/fff_print_tests
LAUNCHER=$B/src/slic3r-app-launcher/slic3r-app-launcher
REPRO="Scenario: An open Arachne line does not end in the air over a gap"
REPRO2="Switching the automatic support recomputes the perimeters only if it keeps the overhang tails"
# Without a configured build there is nothing to resume.
[ -f "$B/CMakeCache.txt" ] || RESUME=0
mkdir -p "$LOG" "$OUT" "$T/fix-src"
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
[ "${RESUME:-0}" = 1 ] && echo "---- resume $(date -u +%FT%TZ)" >> "$LOG/summary.txt" || : > "$LOG/summary.txt"
swap_in() { # swap_in DIR: copy the sources from DIR into the tree and touch them (a sync keeps old mtimes)
  for f in $FILES; do cp "$1/$f" "$LIB/$f"; touch "$LIB/$f"; done; }
for f in $FILES; do cp "$LIB/$f" "$T/fix-src/$f"; done
# A resumed build: the files changed since the last sync are touched, a sync may keep their old mtimes.
[ "${RESUME:-0}" = 1 ] && [ -f "$T/changed.txt" ] && xargs -a "$T/changed.txt" touch

# 1. Configure and build everything at the fix head.
[ "${RESUME:-0}" = 1 ] || rm -f "$B/CMakeCache.txt"
[ "${RESUME:-0}" = 1 ] || cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" \
  > "$LOG/configure.log" 2>&1 || { S "configure FAILED"; tail -40 "$LOG/configure.log"; exit 1; }
BL=$LOG/build-fix${RESUME:+-resume}.log; cmake --build "$B" -j8 > "$BL" 2>&1 || { S "build (fix) FAILED"; tail -60 "$BL"; exit 1; }
S "build (fix) ok"

# 2. Tests at the fix: reproducer, tags, full ctest.
"$TEST" "$REPRO" -s > "$LOG/repro-fix.log" 2>&1; S "reproducer (fix) rc=$? (expect 0)"
"$TEST" "$REPRO2" -s > "$LOG/repro2-fix.log" 2>&1; S "invalidation test (fix) rc=$? (expect 0)"
for tag in "[Perimeters]" "[Bridging]" "[Seams]" "[SupportMaterial]" "[ExtrusionEntity]" "[PrintApply]"; do
  n=$(echo "$tag" | tr -d '[]' | tr 'A-Z' 'a-z')
  "$TEST" "$tag" > "$LOG/tag-$n.log" 2>&1; S "$tag rc=$? $(tail -3 "$LOG/tag-$n.log" | tr '\n' ' ')"
done
ctest --test-dir "$B" -j4 --output-on-failure > "$LOG/ctest.log" 2>&1; S "ctest rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest.log")"
# Known flake (#827): re-run slic3r-shared-tests once if it failed on the script discovery limit case.
if grep -qE '^[[:space:]]*[0-9]+ - slic3r-shared' "$LOG/ctest.log" && grep -q 'Discovery stops a script at its limits' "$LOG/ctest.log"; then
  ctest --test-dir "$B" -R slic3r-shared --output-on-failure > "$LOG/ctest-rerun-shared.log" 2>&1; S "  slic3r-shared-tests re-run rc=$?"; fi
cp "$LAUNCHER" "$LAUNCHER.fix"

# 3. Master source: incremental rebuild of the test and the launcher, the reproducer must be red.
swap_in "$T/master-src"
cmake --build "$B" -j8 --target fff_print_tests slic3r-app-launcher > "$LOG/build-master.log" 2>&1 \
  || { S "build (master) FAILED"; tail -60 "$LOG/build-master.log"; swap_in "$T/fix-src"; exit 1; }
"$TEST" "$REPRO" -s > "$LOG/repro-master.log" 2>&1; S "reproducer (master) rc=$? (expect non-zero)"
"$TEST" "$REPRO2" -s > "$LOG/repro2-master.log" 2>&1; S "invalidation test (master) rc=$? (expect non-zero)"
cp "$LAUNCHER" "$LAUNCHER.master"

# 4. Back to the fix source, so that the build dir matches the fix head.
swap_in "$T/fix-src"
cmake --build "$B" -j8 --target fff_print_tests slic3r-app-launcher > "$LOG/build-restore.log" 2>&1; S "rebuild (fix restored) rc=$?"

# 5. Slices with both launchers, a fresh HOME per slice. A 3MF is sliced with its own configuration, an STL or a
# 3MF whose own configuration fails with the XL set of the E15 corpus.
slice() { # slice BUILD CASE MODEL [args...]
  local b=$1 c=$2 m=$3; shift 3; local d=$OUT/$b/$c; mkdir -p "$d/home"
  if [ "${m##*.}" = 3mf ] && HOME=$d/home timeout 1800 "$LAUNCHER.$b" --export-gcode --no-binary-gcode -o "$d/out.gcode" "$@" "$m" > "$d/log-own.txt" 2>&1; then
    echo own > "$d/profile"
  else
    HOME=$d/home timeout 1800 "$LAUNCHER.$b" "${XL[@]}" --export-gcode --no-binary-gcode -o "$d/out.gcode" "$@" "$m" > "$d/log.txt" 2>&1
    echo "xl rc=$?" > "$d/profile"
  fi; }
export -f slice; export OUT LAUNCHER
rm -rf "$OUT/master" "$OUT/fix" # the slices of an earlier run
M=$T/models
JOBS=$T/jobs.txt; : > "$JOBS"
for b in master fix; do
  echo "$b i135-arachne $M/i135-1f.3mf --perimeter-generator arachne" >> "$JOBS"
  echo "$b i135-classic $M/i135-1f.3mf --perimeter-generator classic" >> "$JOBS"
  # With support the tails are kept: the same G-code on master and the fix.
  echo "$b i135-arachne-support $M/i135-1f.3mf --perimeter-generator arachne --support-material everywhere" >> "$JOBS"
  for m in "$M"/i1[4-6]* "$M"/probes/*.stl; do
    n=$(basename "${m%.*}")
    echo "$b $n $m --perimeter-generator arachne" >> "$JOBS"
  done
done
# XL is an array: declared inside each worker.
xargs -d '\n' -P 4 -I{} bash -c 'XL=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --material-profile "Generic PLA@XL 0.4" --material-profile "Generic PLA@XL 0.4" --no-wipe-tower --skirts 0); slice {}' < "$JOBS" > "$LOG/slices.log" 2>&1

# 6. Summary of the slices: profile, filament, time, identity of master and fix (the timestamp line ignored).
for d in "$OUT"/fix/*/; do
  c=$(basename "$d"); m=$OUT/master/$c/out.gcode; f=$OUT/fix/$c/out.gcode
  fil() { grep -m1 -E '^; (total )?filament used \[g\]' "$1" 2>/dev/null | sed 's/.*= //'; }
  tim() { grep -m1 -E '^; estimated printing time \(normal mode\)' "$1" 2>/dev/null | sed 's/.*= //'; }
  if [ -s "$m" ] && [ -s "$f" ]; then
    # The timestamps and the random ids (config, material) differ between any two slices.
    norm() { grep -v -E '^; generated by|"time": ' "$1" | sed -E 's/[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}/UUID/g'; }
    n=$(diff <(norm "$m") <(norm "$f") | grep -c '^[<>]'); same="$n differing lines"
  else same=missing; fi
  S "$c: $(cat "$OUT/master/$c/profile" 2>/dev/null)/$(cat "$OUT/fix/$c/profile" 2>/dev/null) master $(fil "$m") g $(tim "$m") | fix $(fil "$f") g $(tim "$f") | $same"
done
S "==> Done."
