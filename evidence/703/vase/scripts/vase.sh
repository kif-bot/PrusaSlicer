#!/usr/bin/env bash
# Spiral vase set as a plain print value (#703 rows 18-21), sliced with the command line slicer.
# Usage: vase.sh <slicer executable> <naca_example.3mf> <2.9.7 configuration> <output directory> [<3MF>]
#   naca_example.3mf: the vase mode project of `prusa3d/PrusaSlicer#15578` (fork #214), saved by
#     PrusaSlicer 2.9.6 for a printer that has no profile in the 3.0 bundle, so its mesh is used.
#   2.9.7 configuration: src/slic3r-shared/test/data/legacy_2_9_7_mk4s_full.ini (Original Prusa MK4S).
#   3MF: optional, a 3.0 project with spiral_vase = 1 as a print value written on another commit.
set -u
SLICER=$(readlink -f "$1")
NACA=$(readlink -f "$2")
LEGACY=$(readlink -f "$3")
OUT=$(readlink -f "$4")
OTHER_3MF=${5:+$(readlink -f "$5")}
TOOLS=$(dirname "$(readlink -f "$0")")
mkdir -p "$OUT"
HOME_DIR=$(mktemp -d)
export HOME="$HOME_DIR" XDG_CONFIG_HOME="$HOME_DIR" XDG_CACHE_HOME="$HOME_DIR" SLIC3R_LOGLEVEL=1
cd "$OUT"
slicer() { "$SLICER" --datadir "$HOME_DIR/datadir" "$@"; }
: > summary.txt
log() { echo "$*" >> summary.txt; }

python3 -I "$TOOLS/mesh_from_3mf.py" "$NACA" naca.stl >> summary.txt
python3 -I "$TOOLS/cube.py" cube.stl
# The 2.9.7 configuration with spiral_vase = 1 (converted to the vase mode layer by the import).
sed 's/^spiral_vase = 0$/spiral_vase = 1/' "$LEGACY" > legacy-spiral-vase.ini
# A 3.0 configuration of the default printer with spiral_vase = 1 as a print value; the perimeters,
# infill, top layers and supports of the print preset stay.
slicer --save default.json > /dev/null 2>&1; log "save default.json: exit $?"
python3 -I "$TOOLS/set_spiral_vase.py" default.json native-spiral-vase.json >> summary.txt

run() {
    local name=$1; shift
    slicer --export-gcode -o "$name.gcode" "$@" > /dev/null 2> "$name.stderr.txt"
    local code=$?
    sed -i "s|$HOME_DIR|<home>|g; s|$OUT|<out>|g" "$name.stderr.txt"
    log "== $name: exit $code"
    [ -f "$name.gcode" ] && python3 -I "$TOOLS/vase_layers.py" "$name.gcode" >> summary.txt
}
# 1. A 2.9.7 configuration with spiral_vase = 1 (the legacy import, unchanged).
# The wing is 240 mm tall, the MK4S prints 220 mm: it is scaled to 90 %.
run 1-legacy-config-naca --load legacy-spiral-vase.ini --scale 0.9 --center 125,105 naca.stl
# 2. A 3.0 configuration with spiral_vase = 1 as a print value (--load).
run 2-native-config-naca --load native-spiral-vase.json --center 125,105 naca.stl
run 2-native-config-cube --load native-spiral-vase.json cube.stl
# 3. A 3.0 3MF project of the configuration of case 2, written and sliced by this commit.
slicer --export-3mf -o native-spiral-vase.3mf --load native-spiral-vase.json --center 125,105 naca.stl > /dev/null 2>&1
log "export native-spiral-vase.3mf: exit $?"
run 3-native-3mf native-spiral-vase.3mf
[ -n "$OTHER_3MF" ] && run 3-native-3mf-of-base "$OTHER_3MF"
rm -rf "$HOME_DIR"
