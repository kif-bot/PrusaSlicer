#!/bin/bash
# Runs the V3 corpus through PrusaSlicer 2.9.7.
#
# Environment:
#   P297      command that runs the released 2.9.7 prusa-slicer CLI (e.g. the Flathub build:
#             "flatpak run --command=prusa-slicer com.prusa3d.PrusaSlicer --datadir <dir>"; the data
#             dir holds vendor/PrusaResearch.ini and a PrusaSlicer.ini listing the installed models)
#   SEQDRIVER the comparison driver built against version_2.9.7 (seqdriver297/)
#   RES297    the resources directory of version_2.9.7 (printer gantry geometries)
#   CFG297    directory with <printer key>.ini, full 2.9.7 configs saved with --save
#   STAGE     "driver" (driver only), "gcode" (CLI only), or empty for both; the driver and the
#             released CLI may run on different machines
# Usage: run297.sh <corpus dir> <output dir> [layout ...]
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

slice() { # <printer key> <gcode out> <inputs...>
  local key=$1 out=$2
  shift 2
  profiles 297 "$key"
  $P297 --printer-profile "$P_PRINTER" --print-profile "$P_PRINT" --material-profile "$P_MATERIAL" \
    $P_EXTRA --no-binary-gcode --complete-objects --gcode-label-objects octoprint --export-gcode -o "$out" "$@" \
    > "${out%.gcode}.log" 2>&1
  echo "exit $?" >> "${out%.gcode}.log"
}

for L in "$@"; do
  read -r KEY DUP FILES < <(python3 -I -c '
import json, sys
l = next(l for l in json.load(open(sys.argv[1])) if l["name"] == sys.argv[2])
print(l["printer"], l["duplicate"], " ".join(l["stl_files"]))' "$CORPUS/layouts.json" "$L")
  echo "== $L ($KEY)"
  # Collision verdict of the layout as given, and the sequential arrange (twice).
  if [ "${STAGE:-}" != gcode ]; then
  for RUN in 1 2; do
    "$SEQDRIVER" "$RES297" "$CFG297/$KEY.ini" "$CORPUS/$L.3mf" "$OUT/$L.arr$RUN" > "$OUT/$L.driver$RUN.json" 2> "$OUT/$L.driver$RUN.err"
  done
  fi
  [ "${STAGE:-}" = driver ] && continue
  # G-code of the layout as given (a 3MF keeps its placement).
  slice "$KEY" "$OUT/$L.asis.gcode" "$CORPUS/$L.3mf"
  # G-code of every bed of the first sequential arrange.
  for B in "$OUT/$L".arr1-bed*.3mf; do
    [ -e "$B" ] || continue
    N=${B##*-bed}; N=${N%.3mf}
    slice "$KEY" "$OUT/$L.arr1-bed$N.gcode" "$B"
  done
  # The 2.9.7 CLI's own arrange of the same objects as STL files (not sequential).
  # Note: 2.9.7 crashes (exit 139) on --merge of several STL files, so this is informational.
  STLS=""
  for F in $FILES; do STLS="$STLS $CORPUS/$L/$F.stl"; done
  if [ "$DUP" -gt 1 ]; then
    slice "$KEY" "$OUT/$L.cliarr.gcode" --merge --duplicate "$DUP" $STLS
  else
    slice "$KEY" "$OUT/$L.cliarr.gcode" --merge $STLS
  fi
done
