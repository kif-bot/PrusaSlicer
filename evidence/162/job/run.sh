#!/bin/bash
# E17 Phase B: build master (launcher only) into BUILD_DIR, slice the reproducers with the CLI.
# Run from the source root with DEPS_PREFIX and BUILD_DIR set. Logs: e17job/logs, slices: e17job/out/<case>/.
set -u
ROOT=$PWD; J=$ROOT/e17job; LOG=$J/logs; OUT=$J/out; B=${BUILD_DIR:-$ROOT/build}; M=$J/models
mkdir -p "$LOG" "$OUT"
S() { echo "$*" | tee -a "$LOG/summary.txt"; }
[ "${CASES:-}" ] || : > "$LOG/summary.txt"
LAUNCHER=$B/src/slic3r-app-launcher/slic3r-app-launcher
if [ "${SKIP_BUILD:-0}" != 1 ]; then
  [ -f "$B/CMakeCache.txt" ] || cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS_PREFIX" \
    > "$LOG/configure.log" 2>&1 || { S "configure FAILED"; tail -40 "$LOG/configure.log"; exit 1; }
  cmake --build "$B" -j8 --target slic3r-app-launcher > "$LOG/build.log" 2>&1 || { S "build FAILED"; tail -60 "$LOG/build.log"; exit 1; }
  S "build ok"
fi
mkdir -p "$J/h0"; HOME=$J/h0 "$LAUNCHER" --help > "$LOG/help.txt" 2>&1
HOME=$J/h0 "$LAUNCHER" --help-fff > "$LOG/help-fff.txt" 2>&1
slice() { # slice CASE MODEL [args...]
  local c=$1 m=$M/$2; shift 2; local d=$OUT/$c; rm -rf "$d"; mkdir -p "$d/home"
  local MK4=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4" --center 125,105)
  run() { HOME=$d/home timeout 1800 "$LAUNCHER" --export-gcode --no-binary-gcode -o "$d/out.gcode" "$@" > "$d/log-$tag.txt" 2>&1; }
  if [ "${m##*.}" = 3mf ]; then
    tag=own; run "$@" "$m" && { echo own > "$d/profile"; return; }
    tag=pm; run "$@" "${m%.3mf}-pm.3mf" && { echo pm > "$d/profile"; return; }
    tag=pmc; run "$@" --center 125,105 "${m%.3mf}-pm.3mf" && { echo pm-center > "$d/profile"; return; }
    tag=mk4; run "${MK4[@]}" "$@" "$m"; echo "mk4 rc=$?" > "$d/profile"
  else
    tag=mk4; run "${MK4[@]}" "$@" "$m"; echo "mk4 rc=$?" > "$d/profile"
  fi; }
export -f slice; export OUT LAUNCHER M
grep -v "^#" "$J/${CASES:-cases.txt}" | grep . | xargs -d '\n' -P 4 -I{} bash -c 'slice {}' > "$LOG/slices.log" 2>&1
# plate fallback: nine objects given separately
if [ -z "${CASES:-}" ] && [ ! -s "$OUT/g-plate-dup/out.gcode" ]; then
  bash -c "slice g-plate-9 g-pin.stl $(for i in 1 2 3 4 5 6 7 8; do echo -n "$M/g-pin.stl "; done)" >> "$LOG/slices.log" 2>&1
fi
for d in "$OUT"/*/; do c=$(basename "$d"); [ -e "$d/out.gcode.gz" ] && [ ! -e "$d/out.gcode" ] && continue
  if [ -s "$d/out.gcode" ]; then
    S "$c: $(cat "$d/profile") $(grep -m1 -E '^; (total )?filament used \[g\]' "$d/out.gcode" | sed 's/.*= //') g"
    gzip -6 -f "$d/out.gcode"
  else
    for f in "$d"/log-*.txt; do S "$c: FAILED $(basename "$f"): $(grep -iE 'error|fail|outside|cannot|unknown' "$f" | head -2 | tr '\n' ' ' | cut -c1-300)"; done
  fi
done
S "==> Done."
