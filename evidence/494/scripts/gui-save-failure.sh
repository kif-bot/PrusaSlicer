#!/usr/bin/env bash
# Opens a project whose file is read-only in the desktop app, saves it with Ctrl+S and takes
# screenshots. Run from the workdir root inside the build environment:
#   bash evidence-494/scripts/gui-save-failure.sh <new output dir>
set -u
BUILD=${BUILD:-build-prusaslicer3-u26}
L=$BUILD/src/slic3r-app-launcher/slic3r-app-launcher
OUT=$1
mkdir "$OUT" || { echo "$OUT must be a new directory"; exit 1; }
export HOME=$PWD/$OUT/home; mkdir -p "$HOME"     # throwaway profile
# The project folder: new for this run, outside the output directory, so that the paths shown in
# the screenshots are short.
P=$(mktemp -d /tmp/project.XXXXXX)
printf 'solid c\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 20 0 0\nvertex 0 20 0\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 0 20 0\nvertex 0 0 20\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 0 0 20\nvertex 20 0 0\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 20 0 0\nvertex 0 0 20\nvertex 0 20 0\nendloop\nendfacet\nendsolid c\n' > "$P/tetra.stl"
"$L" --datadir "$P/dd" --export-3mf -o "$P/project.3mf" "$P/tetra.stl" > /dev/null 2>&1 || { echo "no project"; exit 1; }
rm -rf "$P/dd" "$P/tetra.stl"
# The project file may be read, not written (for example a file from a read-only share).
chmod 444 "$P/project.3mf"
HASH=$(sha256sum < "$P/project.3mf" | cut -c1-16)

export DISPLAY=:96 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :96 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
sleep 1; openbox & sleep 1
A="Authorization: Basic $(printf 'test:pw' | base64)"
U=http://127.0.0.1:18096
stop_app() {
    kill -- -$APID 2>/dev/null; sleep 3; kill -9 -- -$APID 2>/dev/null
}
start_app() {
    setsid dbus-run-session -- "$L" --test 18096:pw "$@" >> "$OUT/app.log" 2>&1 & APID=$!
    for i in $(seq 1 120); do curl -sf -H "$A" $U/status | grep -q '"ready":true' && break; sleep 1; done
    sleep 3
}
# The first start creates the profile; mark it initialized so that the welcome wizard is skipped.
start_app
stop_app
sed -i 's/"initialized": false/"initialized": true/' "$HOME"/.config/PrusaSlicer3-dev/shared_runtime/PrusaSlicer.json
start_app "$P/project.3mf"
sleep 3
import -window root "$OUT/0-opened.png"
curl -s -H "$A" -X POST $U/key -d '{"action":"down","key":"S","mods":["ctrl"]}'; echo
curl -s -H "$A" -X POST $U/key -d '{"action":"up","key":"S","mods":["ctrl"]}'; echo
sleep 5
alive=$(curl -sf -H "$A" $U/status > /dev/null && echo yes || echo no)
import -window root "$OUT/1-after-save.png"
curl -s -H "$A" $U/dialogs > "$OUT/dialogs.json"
NOW=$(sha256sum < "$P/project.3mf" | cut -c1-16)
{
    echo "app alive after Ctrl+S: $alive"
    echo "app process: $(kill -0 $APID 2>/dev/null && echo running || echo "exited")"
    echo "project file: $([ "$NOW" = "$HASH" ] && echo "unchanged ($NOW)" || echo "CHANGED ($NOW)")"
    echo "files in the project folder: $(ls -A "$P" | tr '\n' ' ')"
} | tee "$OUT/result.txt"
stop_app; kill $XPID
chmod -R u+w "$P"; rm -r "$P"
grep -aiE "terminate|what\(\)|Saving the project|ProjectInteractor|filesystem" "$OUT/app.log" \
    | sed -E 's#^\[[^]]*\] ##; s#/tmp/project\.[A-Za-z0-9]+#<project folder>#g' > "$OUT/app-excerpt.log"
cat "$OUT/app-excerpt.log"
rm -rf "$OUT/home"
