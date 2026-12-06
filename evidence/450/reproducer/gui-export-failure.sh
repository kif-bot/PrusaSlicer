#!/usr/bin/env bash
# Exports the G-code of a sliced cube from the desktop app while the temporary folder cannot be
# written, and takes screenshots. Run from the workdir root inside the build environment:
#   bash evidence-450/gui-export-failure.sh <output-dir>
set -u
BUILD=${BUILD:-build-prusaslicer3-u26}
OUT=$1
mkdir "$OUT" || { echo "$OUT must be a new directory"; exit 1; }
export HOME=$PWD/$OUT/home; mkdir -p "$HOME"     # throwaway profile
# Temporary folder of the app and the export folder: new for this run, outside the output directory
# so that the paths shown in the screenshots are short.
export TMPDIR=$(mktemp -d /tmp/slicer-tmp.XXXXXX)
EXPORT_DIR=$(mktemp -d /tmp/slicer-out.XXXXXX)
python3 evidence-450/make_cube.py "$OUT/cube.stl"
export DISPLAY=:97 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :97 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
sleep 1; openbox & sleep 1
A="Authorization: Basic $(printf 'test:pw' | base64)"
U=http://127.0.0.1:18097
stop_app() {
    kill -- -$APID; sleep 3; kill -9 -- -$APID 2>/dev/null
}
start_app() {
    setsid dbus-run-session -- "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" --test 18097:pw "$@" >> "$OUT/app.log" 2>&1 & APID=$!
    for i in $(seq 1 120); do curl -sf -H "$A" $U/status | grep -q '"ready":true' && break; sleep 1; done
    sleep 3
}
# The first start creates the profile; mark it initialized so that the welcome wizard is skipped.
start_app
stop_app
sed -i 's/"initialized": false/"initialized": true/' "$HOME"/.config/PrusaSlicer3-dev/shared_runtime/PrusaSlicer.json
start_app "$OUT/cube.stl"
click() {
    curl -s -H "$A" -X POST $U/mouse -d "{\"action\":\"move\",\"x\":$1,\"y\":$2}" > /dev/null
    curl -s -H "$A" -X POST $U/mouse -d "{\"action\":\"down\",\"x\":$1,\"y\":$2}" > /dev/null
    curl -s -H "$A" -X POST $U/mouse -d "{\"action\":\"up\",\"x\":$1,\"y\":$2}" > /dev/null
}
import -window root "$OUT/0-ready.png"
pos=$(curl -s -H "$A" $U/tree | python3 evidence-450/find.py '"Slice"' SliceButton) && click $pos || echo "no Slice button"
sleep 30
import -window root "$OUT/1-sliced.png"
# The temporary folder cannot be written from now on (for example lost permissions).
chmod 555 "$TMPDIR"
# Answer of the save dialog of the export.
curl -s -H "$A" -X POST $U/dialogs/answers \
    -d "{\"answers\":[{\"kind\":\"file\",\"paths\":[\"$EXPORT_DIR/cube.gcode\"]}]}"; echo
curl -s -H "$A" -X POST $U/key -d '{"action":"down","key":"G","mods":["ctrl"]}'; echo
curl -s -H "$A" -X POST $U/key -d '{"action":"up","key":"G","mods":["ctrl"]}'; echo
sleep 8
import -window root "$OUT/2-after-export.png"
curl -s -H "$A" $U/dialogs > "$OUT/dialogs.json"
chmod 755 "$TMPDIR"
echo "exported files: $(ls "$EXPORT_DIR")"
echo "app alive: $(curl -sf -H "$A" $U/status > /dev/null && echo yes || echo no)"
stop_app; kill $XPID
rm -r "$TMPDIR" "$EXPORT_DIR"
grep -iE "ResultExportDataFinalizer|Failed to open|temporary" "$OUT/app.log" | sed -E 's#^\[[^]]*\] ##' > "$OUT/app-excerpt.log"
cat "$OUT/app-excerpt.log"
