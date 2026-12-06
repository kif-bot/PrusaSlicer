#!/usr/bin/env bash
# Opens a project of a multi-tool printer whose layer height no vendor tool print preset has
# (0.17 mm), saves the print preset from the print settings and takes screenshots of the save
# dialog and of the presets selected afterwards. The app runs without the test server, which
# would answer the modal save dialog without showing it, and is driven by clicks at the positions
# of a maximized 1600x1000 window. Run from the workdir root inside the build environment:
#   bash evidence-459/gui-save-print.sh <output-dir>
# UNTICK="<y> ..." unticks the check boxes at these heights in the save dialog first (bottom up),
# to save the print settings only where the dialog allows it.
set -u
BUILD=${BUILD:-build-prusaslicer3-u26}
L=$PWD/$BUILD/src/slic3r-app-launcher/slic3r-app-launcher
OUT=$1
mkdir "$OUT" || { echo "$OUT must be a new directory"; exit 1; }
export HOME=$PWD/$OUT/home; mkdir -p "$HOME"     # throwaway profile
python3 evidence-459/make_cube.py "$OUT/cube.stl"
# The project: Prusa CORE One INDX 4T with its default presets and a layer height of 0.17 mm.
P="Prusa CORE One INDX 4T 0.4 HF, 0.4 HF, 0.4 HF, 0.4 HF"
T="0.20mm Balanced ★ @COREONEINDX 0.4HF"
M="Prusament PLA @COREONEINDX HF0.4@COREONEINDX 0.4"
args=(--printer-profile "$P" --print-profile "0.20mm")
for i in 1 2 3 4; do args+=(--tool-print-profile "$T" --material-profile "$M"); done
"$L" "${args[@]}" --layer-height 0.17 --export-3mf -o "$OUT/project.3mf" "$OUT/cube.stl" > "$OUT/cli.log" 2>&1 \
    || { echo "3MF export failed"; exit 1; }
export DISPLAY=:95 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :95 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
sleep 1; openbox & sleep 1
stop_app() { kill -- -$APID; sleep 3; kill -9 -- -$APID 2>/dev/null; }
start_app() {
    setsid dbus-run-session -- "$L" "$@" >> "$OUT/app.log" 2>&1 & APID=$!
    for i in $(seq 1 120); do xdotool search --name 'PrusaSlicer-3' > /dev/null 2>&1 && break; sleep 1; done
    sleep 15
}
click() { xdotool mousemove "$1" "$2"; sleep 0.5; xdotool mousemove "$(($1 + 1))" "$2"; sleep 0.3; xdotool mousedown 1; sleep 0.15; xdotool mouseup 1; sleep "${3:-2}"; }
shot() { import -window root "$OUT/$1.png"; }
# The first start creates the profile; mark it initialized so that the welcome wizard is skipped.
start_app
stop_app
sed -i 's/"initialized": false/"initialized": true/' "$HOME"/.config/PrusaSlicer3-dev/shared_runtime/PrusaSlicer.json
start_app "$OUT/project.3mf"
click 1567 73                 # close the sidebar of the loaded object
shot 1-project
click 1567 407 3              # print settings
shot 2-print-settings
click 1243 935 4              # "Save preset"
shot 3-save-dialog
if [ -n "${UNTICK:-}" ]; then
    for y in $UNTICK; do click 535 "$y" 1; done
    shot 3-save-dialog-print-only
fi
xdotool key Return; sleep 4   # save with the suggested names
shot 4-after-save
click 1275 281                # close the print settings
shot 5-presets
find "$HOME"/.config/PrusaSlicer3-dev -path '*user*' -name '*.yaml' -printf '%f\n' 2>/dev/null | sort > "$OUT/user-presets.txt"
stop_app; kill $XPID
