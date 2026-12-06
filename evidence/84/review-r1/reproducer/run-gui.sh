#!/usr/bin/env bash
# E04 reproducer: start the desktop app headless (Xvfb) with files on the command line and record
# what the plater shows, through the in-app test server (--test PORT:PASSWORD).
#
# Usage, from the root of a source tree with a Release build:
#   evidence-4/reproducer/run-gui.sh OUT_DIR FILE...
# FILE names are created in OUT_DIR first: *.stl is a generated 20 mm cube, project.3mf is
# exported from such a cube by the CLI of the same build, *.gcode is a two-line G-code file.
set -u
BUILD=${BUILD:-build-prusaslicer3-u26}
PORT=${PORT:-18090}
DISPLAY_NUM=${DISPLAY_NUM:-:98}
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(pwd)
APP=$ROOT/$BUILD/src/slic3r-app-launcher/slic3r-app-launcher
OUT=$1; shift
rm -rf "$OUT"; mkdir -p "$OUT"; cd "$OUT"

export HOME=$PWD/.gui-home; mkdir -p "$HOME"   # throwaway profile
for f in "$@"; do
    case "$f" in
    project.3mf)
        python3 "$HERE/gen_models.py" boxed.stl
        "$APP" --export-3mf --output project.3mf boxed.stl > cli.log 2>&1 || echo "3MF export failed";;
    *.stl|*.STL) python3 "$HERE/gen_models.py" "$f";;
    *.gcode) printf 'G28\nG1 X10 Y10\n' > "$f";;
    esac
done

export DISPLAY=$DISPLAY_NUM LIBGL_ALWAYS_SOFTWARE=1
Xvfb "$DISPLAY_NUM" -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 1; openbox > /dev/null 2>&1 & sleep 1
dbus-run-session -- "$APP" --test "$PORT:pw" "$@" > app.log 2>&1 & APID=$!
AUTH="Authorization: Basic $(printf 'test:pw' | base64)"
api() { curl -sf -H "$AUTH" "http://127.0.0.1:$PORT$1" "${@:2}"; }

for i in $(seq 1 180); do
    api /status > status.json 2>/dev/null && grep -q '"ready":true' status.json && break
    sleep 1
done
echo "status: $(cat status.json)"
sleep 20   # loading runs in jobs
# Dismiss the "EARLY PREVIEW" welcome dialog of a fresh profile ("Get started", canvas coordinates).
for action in move down up; do
    api /mouse -X POST -d '{"action":"'"$action"'","x":755,"y":749}' > /dev/null
done
sleep 2
api /dialogs > dialogs.json; echo "dialogs: $(cat dialogs.json)"
api /tree > tree.json
api /screenshot -o canvas.png; echo "canvas screenshot rc=$?"
import -window root screen.png; echo "screen screenshot rc=$?"
kill "$APID" 2>/dev/null; sleep 3; kill "$XPID" 2>/dev/null
python3 "$HERE/summarize_tree.py" tree.json
