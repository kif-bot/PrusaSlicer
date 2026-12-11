#!/bin/bash
# #148 thin interface under walls between regions: build, tests, slices, master against the fix.
# Run from the root of the source tree of the fix head, with 8 CPUs. DEPS_PREFIX is the prefix of the
# dependency bundle; BUILD_DIR the build tree (default: build). Before running, put the master
# PrintObject.cpp into t148/master-src/ and the models into t148/models/ (i148.3mf, i135.3mf, i147.3mf,
# i149.3mf and the mmu-*.3mf of the evidence).
# Stages log to t148/logs/<stage>.log and t148/logs/summary.txt; slices go to t148/out/{master,fix}/<case>/.
set -u
ROOT=$PWD; T=$ROOT/t148; LOG=$T/logs; OUT=$T/out; B=${BUILD_DIR:-$ROOT/build}
LIB=$ROOT/src/libslic3r/src/libslic3r
# Only the .cpp is swapped: the master PrintObject.cpp does not define the new private method, which nothing
# else calls, so the fix Print.hpp can stay and the swap rebuilds one file instead of everything using Print.hpp.
FILES="PrintObject.cpp"
TEST=$B/tests/fff_print/fff_print_tests
LAUNCHER=$B/src/slic3r-app-launcher/slic3r-app-launcher
REPRO="Walls of a part starting inside another region get a bridge and a solid layer under them"
GUARDS=("A part with the perimeter extruder of the box gets no interface"
        "A part resting on the top of the box gets no interface"
        "A part with its own perimeter extruder from the bed to the top gets no interface"
        "With interface shells the walls between regions get no extra interface"
        "A single material object gets no interface"
        "A modifier with another perimeter count gets no interface")
mkdir -p "$LOG" "$OUT" "$T/fix-src"
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
[ "${RESUME:-0}" = 1 ] || : > "$LOG/summary.txt"
swap_in() { for f in $FILES; do cp "$1/$f" "$LIB/$f"; touch "$LIB/$f"; done; }
for f in $FILES; do cp "$LIB/$f" "$T/fix-src/$f"; done
grep -q support_walls_between_regions "$T/fix-src/PrintObject.cpp" || { S "fix sources missing the step"; exit 1; }
! grep -q support_walls_between_regions "$T/master-src/PrintObject.cpp" || { S "master-src is not master"; exit 1; }

# 1. Configure and build everything at the fix head. RESUME=1 reuses a finished build.
[ "${RESUME:-0}" = 1 ] || rm -f "$B/CMakeCache.txt"
[ "${RESUME:-0}" = 1 ] || cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" \
  > "$LOG/configure.log" 2>&1 || { S "configure FAILED"; tail -40 "$LOG/configure.log"; exit 1; }
cmake --build "$B" -j8 > "$LOG/build-fix.log" 2>&1 || { S "build (fix) FAILED"; tail -80 "$LOG/build-fix.log"; exit 1; }
S "build (fix) ok"

# 2. Tests at the fix: reproducer and guards, tags, full ctest.
"$TEST" "$REPRO" -s > "$LOG/repro-fix.log" 2>&1; S "reproducer (fix) rc=$? (expect 0)"
for g in "${GUARDS[@]}"; do "$TEST" "$g" > "$LOG/guard-fix.log.tmp" 2>&1; rc=$?; cat "$LOG/guard-fix.log.tmp" >> "$LOG/guards-fix.log"; S "guard (fix) rc=$rc (expect 0): $g"; done
for tag in Shells Fill Perimeters PrintObject Multi; do
  "$TEST" "[$tag]" > "$LOG/tag-$tag.log" 2>&1; S "[$tag] rc=$? $(tail -3 "$LOG/tag-$tag.log" | tr '\n' ' ')"
done
ctest --test-dir "$B" -j4 --output-on-failure > "$LOG/ctest.log" 2>&1; S "ctest rc=$? $(grep -E 'tests passed|tests failed' "$LOG/ctest.log")"
grep -E '^[[:space:]]*[0-9]+ - ' "$LOG/ctest.log" | while read -r l; do S "  failed: $l"; done
cp "$LAUNCHER" "$LAUNCHER.fix"

# 3. Master PrintObject.cpp: incremental rebuild of the tests and the launcher; reproducer red, guards green.
swap_in "$T/master-src"
cmake --build "$B" -j8 --target fff_print_tests slic3r-app-launcher > "$LOG/build-master.log" 2>&1 \
  || { S "build (master) FAILED"; tail -60 "$LOG/build-master.log"; swap_in "$T/fix-src"; exit 1; }
"$TEST" "$REPRO" -s > "$LOG/repro-master.log" 2>&1; S "reproducer (master) rc=$? (expect non-zero)"
for g in "${GUARDS[@]}"; do "$TEST" "$g" > "$LOG/guard-master.log.tmp" 2>&1; rc=$?; cat "$LOG/guard-master.log.tmp" >> "$LOG/guards-master.log"; S "guard (master) rc=$rc (expect 0): $g"; done
cp "$LAUNCHER" "$LAUNCHER.master"

# 4. Back to the fix sources, so the build tree matches the fix head.
swap_in "$T/fix-src"
cmake --build "$B" -j8 --target fff_print_tests slic3r-app-launcher > "$LOG/build-restore.log" 2>&1; S "rebuild (fix restored) rc=$?"
cmp -s "$LAUNCHER" "$LAUNCHER.fix" && S "restored launcher identical to the fix launcher" || S "restored launcher differs from the first fix build (check)"

# 5. Slices with both launchers, a fresh HOME each. A 3MF slices with its own config; otherwise (STL/OBJ,
#    or a project 3.0 refuses) with a single-extruder MK4 set. Arc fitting stays as configured; the
#    measurement splits G2/G3.
MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4" --center 125,105)
slice() { # slice BUILD CASE MODEL [args...]
  local b=$1 c=$2 m=$3; shift 3; local d=$OUT/$b/$c; rm -rf "$d"; mkdir -p "$d/home"
  if [ "${m##*.}" = 3mf ] && HOME=$d/home timeout 3600 "$LAUNCHER.$b" --export-gcode --no-binary-gcode -o "$d/out.gcode" "$@" "$m" > "$d/log.txt" 2>&1; then
    echo own > "$d/profile"
  else
    HOME=$d/home timeout 3600 "$LAUNCHER.$b" "${MK4[@]}" --export-gcode --no-binary-gcode -o "$d/out.gcode" "$@" "$m" > "$d/log.txt" 2>&1
    echo "mk4 rc=$?" > "$d/profile"
  fi; }
M=$T/models; D=$ROOT/tests/data
CASES=(
  "i148 $M/i148.3mf"                                      # the reported situation: expected to change
  "i148-interface-shells $M/i148.3mf --interface-shells"  # guard: step skipped, identical
  "mmu-funnel $M/mmu-funnel.3mf"                          # synthetic MMU, shallow sloped boundary: changes
  "mmu-sphere $M/mmu-sphere.3mf"                          # synthetic MMU, sphere inside a box: identical to master
  "mmu-columns $M/mmu-columns.3mf"                        # synthetic MMU, vertical boundaries only: identical
  "i135 $M/i135.3mf" "i147 $M/i147.3mf" "i149 $M/i149.3mf" # single material corpus: identical
  "seam_test_object $D/seam_test_object.3mf" "frog_legs $D/frog_legs.obj" "extruder_idler $D/extruder_idler.obj"
)
for b in master fix; do for c in "${CASES[@]}"; do eval "slice $b $c" & while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done; done; done; wait

# 6. Summary: profile, filament, time per output file and in total, identity of master and fix (the generator line,
#    the metadata time and the per-run random config and material ids ignored). Filament deltas above 3 % are flagged for the coordinator.
fil() { grep -m1 -E '^; (total )?filament used \[g\]' "$1" 2>/dev/null | sed 's/.*= //'; }
tim() { grep -m1 -E '^; estimated printing time \(normal mode\)' "$1" 2>/dev/null | sed 's/.*= //'; }
secs() { echo "$1" | awk '{s=0; for(i=1;i<=NF;i++){v=$i; u=substr(v,length(v)); n=substr(v,1,length(v)-1); s+=n*(u=="d"?86400:u=="h"?3600:u=="m"?60:1)} print s}'; }
for c in "${CASES[@]}"; do
  c=${c%% *}
  S "$c: profile master $(cat "$OUT/master/$c/profile" 2>/dev/null) / fix $(cat "$OUT/fix/$c/profile" 2>/dev/null)"
  fm=0; ff=0; tm=0; tf=0
  for f in "$OUT/fix/$c"/out*.gcode; do
    [ -e "$f" ] || { S "  no G-code (fix): $(tail -3 "$OUT/fix/$c/log.txt" | tr '\n' ' ')"; continue; }
    n=$(basename "$f"); m=$OUT/master/$c/$n
    if [ -s "$m" ]; then same=$(cmp -s <(grep -vE '^; generated by|"(time|config_id)": "|"slicer_material": \{"id"|^;[[:space:]]+"id": "[0-9a-f-]{36}"' "$m") <(grep -vE '^; generated by|"(time|config_id)": "|"slicer_material": \{"id"|^;[[:space:]]+"id": "[0-9a-f-]{36}"' "$f") && echo identical || echo DIFFER); else same=missing-master; fi
    S "  $n: master $(fil "$m") g $(tim "$m") | fix $(fil "$f") g $(tim "$f") | $same"
    fm=$(awk -v a="$fm" -v b="$(fil "$m")" 'BEGIN{print a+b}'); ff=$(awk -v a="$ff" -v b="$(fil "$f")" 'BEGIN{print a+b}')
    tm=$((tm + $(secs "$(tim "$m")"))); tf=$((tf + $(secs "$(tim "$f")")))
  done
  awk -v fm="$fm" -v ff="$ff" -v tm="$tm" -v tf="$tf" -v c="$c" 'BEGIN{
    if (fm > 0 && tm > 0) { df = 100*(ff-fm)/fm; dt = 100*(tf-tm)/tm
      printf "  total: filament %.2f -> %.2f g (%+.2f %%), time %d -> %d s (%+.2f %%)%s\n", fm, ff, df, tm, tf, dt, (df > 3 ? "  ** ABOVE +3 % FILAMENT: tell the coordinator **" : "") }}' | tee -a "$LOG/summary.txt"
done
S "==> Done."
