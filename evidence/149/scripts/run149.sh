#!/bin/bash
# Fix of the support under the unsupported edges of bridges: build, tests and slices, master against the fix.
# Run from the root of the source tree of the fix head, with 8 CPUs. DEPS_PREFIX is the prefix of the dependency bundle.
# Stages log to t149/logs/<stage>.log and t149/logs/summary.txt; slices go to t149/out/{master,fix}/<case>/.
set -u
ROOT=$PWD; T=$ROOT/t149; LOG=$T/logs; OUT=$T/out; B=$ROOT/build
LIB=$ROOT/src/libslic3r/src/libslic3r
FILES="Support/SupportCommon.cpp LayerRegion.cpp LayerRegion.hpp"
TEST=$B/tests/fff_print/fff_print_tests
LAUNCHER=$B/src/slic3r-app-launcher/slic3r-app-launcher
REPRO="SupportMaterial: Without support of bridges the bridge extrusions start over the support"
mkdir -p "$LOG" "$OUT" "$T/fix-src"
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
[ "${RESUME:-0}" = 1 ] || : > "$LOG/summary.txt"
swap_in() { # swap_in DIR: copy the three sources from DIR into the tree, touch them (rsync keeps old mtimes)
  for f in $FILES; do cp "$1/$f" "$LIB/$f"; touch "$LIB/$f"; done; }
for f in $FILES; do mkdir -p "$T/fix-src/$(dirname "$f")"; cp "$LIB/$f" "$T/fix-src/$f"; done

# 1. Configure and build everything at the fix head (the stale cache of a failed configure is dropped).
# RESUME=1 reuses a finished build: no reconfigure, and the build below is an incremental no-op.
[ "${RESUME:-0}" = 1 ] || rm -f "$B/CMakeCache.txt"
[ "${RESUME:-0}" = 1 ] || cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" \
  > "$LOG/configure.log" 2>&1 || { S "configure FAILED"; tail -40 "$LOG/configure.log"; exit 1; }
BL=$LOG/build-fix${RESUME:+-resume}.log; cmake --build "$B" -j8 > "$BL" 2>&1 || { S "build (fix) FAILED"; tail -60 "$BL"; exit 1; }
S "build (fix) ok"

# 2. Tests at the fix: reproducer, tags, full ctest.
"$TEST" "$REPRO" -s > "$LOG/repro-fix.log" 2>&1; S "reproducer (fix) rc=$? (expect 0)"
"$TEST" "[SupportMaterial]" > "$LOG/tag-supportmaterial.log" 2>&1; S "[SupportMaterial] rc=$? $(tail -3 "$LOG/tag-supportmaterial.log" | tr '\n' ' ')"
"$TEST" "[Bridging]" > "$LOG/tag-bridging.log" 2>&1; S "[Bridging] rc=$? $(tail -3 "$LOG/tag-bridging.log" | tr '\n' ' ')"
"$B/tests/libslic3r/libslic3r_tests" "[SupportSpotsGenerator]" > "$LOG/tag-supportspots.log" 2>&1; S "[SupportSpotsGenerator] rc=$?"
ctest --test-dir "$B" -j4 --output-on-failure > "$LOG/ctest.log" 2>&1; S "ctest rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest.log")"
# Known flake (#827): re-run slic3r-shared-tests once if it failed on the script discovery limit case.
if grep -qE '^[[:space:]]*[0-9]+ - slic3r-shared' "$LOG/ctest.log" && grep -q 'Discovery stops a script at its limits' "$LOG/ctest.log"; then
  ctest --test-dir "$B" -R slic3r-shared --output-on-failure > "$LOG/ctest-rerun-shared.log" 2>&1; S "  slic3r-shared-tests re-run rc=$?"; fi
cp "$LAUNCHER" "$LAUNCHER.fix"

# 3. Master sources: incremental rebuild of the test and the launcher, reproducer must be red.
swap_in "$T/master-src"
cmake --build "$B" -j8 --target fff_print_tests slic3r-app-launcher > "$LOG/build-master.log" 2>&1 \
  || { S "build (master) FAILED"; tail -60 "$LOG/build-master.log"; swap_in "$T/fix-src"; exit 1; }
"$TEST" "$REPRO" -s > "$LOG/repro-master.log" 2>&1; S "reproducer (master) rc=$? (expect non-zero)"
for sec in snug grid organic; do
  "$TEST" "$REPRO" -c "$sec" > "$LOG/repro-master-$sec.log" 2>&1; S "  section $sec (master) rc=$?"
done
cp "$LAUNCHER" "$LAUNCHER.master"

# 4. Back to the fix sources, so the build dir matches the fix head.
swap_in "$T/fix-src"
cmake --build "$B" -j8 --target fff_print_tests slic3r-app-launcher > "$LOG/build-restore.log" 2>&1; S "rebuild (fix restored) rc=$?"
for sec in snug grid organic; do
  "$TEST" "$REPRO" -c "$sec" > "$LOG/repro-fix-$sec.log" 2>&1; S "  section $sec (fix) rc=$?"
done

# 5. Slices with both launchers. A fresh HOME per slice.
XL=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm STRUCTURAL @XL 0.4"
    --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --material-profile "Generic PLA@XL 0.4" --material-profile "Generic PLA@XL 0.4"
    --no-wipe-tower --skirts 0)
slice() { # slice BUILD CASE MODEL [args...]: own config of a 3MF, the XL set for an STL or when the own config fails
  local b=$1 c=$2 m=$3; shift 3; local d=$OUT/$b/$c; mkdir -p "$d/home"
  if [ "${m##*.}" = 3mf ] && HOME=$d/home timeout 1800 "$LAUNCHER.$b" --export-gcode --no-binary-gcode -o "$d/out.gcode" "$@" "$m" > "$d/log.txt" 2>&1; then
    echo own > "$d/profile"
  else
    HOME=$d/home timeout 1800 "$LAUNCHER.$b" "${XL[@]}" --export-gcode --no-binary-gcode -o "$d/out.gcode" "$@" "$m" > "$d/log.txt" 2>&1
    echo "xl rc=$?" > "$d/profile"
  fi; }
export -f slice; export OUT LAUNCHER
M=$T/models
JOBS=$T/jobs.txt; : > "$JOBS"
for b in master fix; do
  printf '%s\n' \
    "$b i149-snug $M/i149.3mf" \
    "$b i149-grid $M/i149.3mf --support-material-style grid" \
    "$b i149-organic $M/i149.3mf --support-material-style organic" \
    "$b i149-guard-nosupport $M/i149.3mf --support-material none" \
    "$b i149-guard-bridges-supported $M/i149.3mf --no-dont-support-bridges" >> "$JOBS"
  for m in "$M"/i1[3-5]*; do
    case $m in */i149.3mf) continue;; esac
    n=$(basename "${m%.*}")
    echo "$b $n $m --support-material everywhere --dont-support-bridges" >> "$JOBS"
  done
done
# XL is an array: re-declare it inside each worker.
xargs -d '\n' -P 4 -I{} bash -c 'XL=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --material-profile "Generic PLA@XL 0.4" --material-profile "Generic PLA@XL 0.4" --no-wipe-tower --skirts 0); slice {}' < "$JOBS" > "$LOG/slices.log" 2>&1

# 6. Summary of the slices: profile, filament, time, identity of master and fix (the timestamp line ignored).
for d in "$OUT"/fix/*/; do
  c=$(basename "$d"); m=$OUT/master/$c/out.gcode; f=$OUT/fix/$c/out.gcode
  fil() { grep -m1 -E '^; (total )?filament used \[g\]' "$1" 2>/dev/null | sed 's/.*= //'; }
  tim() { grep -m1 -E '^; estimated printing time \(normal mode\)' "$1" 2>/dev/null | sed 's/.*= //'; }
  if [ -s "$m" ] && [ -s "$f" ]; then same=$(cmp -s <(grep -v '^; generated by' "$m") <(grep -v '^; generated by' "$f") && echo identical || echo differ); else same=missing; fi
  S "$c: $(cat "$OUT/master/$c/profile" 2>/dev/null)/$(cat "$OUT/fix/$c/profile" 2>/dev/null) master $(fil "$m") g $(tim "$m") | fix $(fil "$f") g $(tim "$f") | $same"
done
S "==> Done."
