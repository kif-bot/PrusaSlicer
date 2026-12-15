#!/bin/bash
# Runs the V3 corpus through the PrusaSlicer 3.0 CLI (fork master).
#
# Environment:
#   P30  command that runs the 3.0 CLI, e.g. "<build>/src/slic3r-app-launcher/slic3r-app-launcher
#        --datadir <empty dir>"
# Usage: run30.sh <corpus dir> <output dir> [layout ...]
set -u
CORPUS=$1
OUT=$2
shift 2
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/profiles.sh"
mkdir -p "$OUT"

if [ $# -eq 0 ]; then
  set -- $(python3 -I -c 'import json,sys; print(" ".join(l["name"] for l in json.load(open(sys.argv[1]))))' "$CORPUS/layouts.json")
fi

run() { # <printer key> <log> <args...>
  local key=$1 log=$2
  shift 2
  profiles 30 "$key"
  $P30 --printer-profile "$P_PRINTER" --print-profile "$P_PRINT" --material-profile "$P_MATERIAL" \
    $P_EXTRA --complete-objects --gcode-label-objects octoprint "$@" > "$log" 2>&1
  echo "exit $?" >> "$log"
}

# A 3MF that carries its own configuration is sliced without profile options: with them, the
# objects of the beds after the first are dropped (fork issue #480).
run_project() { # <log> <args...>
  local log=$1
  shift
  $P30 --complete-objects --gcode-label-objects octoprint "$@" > "$log" 2>&1
  echo "exit $?" >> "$log"
}

for L in "$@"; do
  read -r KEY DUP FILES < <(python3 -I -c '
import json, sys
l = next(l for l in json.load(open(sys.argv[1])) if l["name"] == sys.argv[2])
print(l["printer"], l["duplicate"], " ".join(l["stl_files"]))' "$CORPUS/layouts.json" "$L")
  echo "== $L ($KEY)"
  # The layout as given: collision warning (stderr) and G-code of every bed.
  mkdir -p "$OUT/$L.asis"
  run "$KEY" "$OUT/$L.asis.log" --export-gcode -o "$OUT/$L.asis/" "$CORPUS/$L.3mf"
  case "$L" in issue*)
    mkdir -p "$OUT/$L.project"
    run_project "$OUT/$L.project.log" --export-gcode -o "$OUT/$L.project/" "$CORPUS/$L.3mf"
    mkdir -p "$OUT/$L.project-strict"
    run_project "$OUT/$L.project-strict.log" --fail-on-sequential-collision --export-gcode -o "$OUT/$L.project-strict/" "$CORPUS/$L.3mf";;
  esac
  # Strict mode: exit code 3 and no output on a collision.
  mkdir -p "$OUT/$L.strict"
  run "$KEY" "$OUT/$L.strict.log" --fail-on-sequential-collision --export-gcode -o "$OUT/$L.strict/" "$CORPUS/$L.3mf"
  # Sequential arrange of the same objects (STL input), twice; then slice each arranged 3MF.
  STLS=""
  for F in $FILES; do STLS="$STLS $CORPUS/$L/$F.stl"; done
  DUPARG=""
  [ "$DUP" -gt 1 ] && DUPARG="--duplicate $DUP"
  for RUN in 1 2; do
    run "$KEY" "$OUT/$L.arr$RUN.log" --merge $DUPARG --export-3mf -o "$OUT/$L.arr$RUN.3mf" $STLS
    if [ -e "$OUT/$L.arr$RUN.3mf" ]; then
      mkdir -p "$OUT/$L.arr$RUN"
      run_project "$OUT/$L.arr$RUN.slice.log" --export-gcode -o "$OUT/$L.arr$RUN/" "$OUT/$L.arr$RUN.3mf"
    fi
  done
done
