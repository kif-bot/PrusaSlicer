#!/usr/bin/env bash
# Opens a project in the desktop app headless and records its state through the test server.
# Usage: gui.sh <build dir> <project> <output dir> [step...]   (run from the workdir root)
set -u
BUILD=$1; PROJECT=$(readlink -f "$2"); OUT=$3
mkdir -p "$OUT"; OUT=$(readlink -f "$OUT")
export HOME=$(mktemp -d)
# Skip the first-run wizard: the project carries its own printer.
mkdir -p "$HOME/datadir/shared_runtime"
echo '{"app_config_settings":{"initialized":true,"show_splash_screen":false}}' > "$HOME/datadir/shared_runtime/PrusaSlicer.json"
export DISPLAY=:97 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :97 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
sleep 1; openbox & OPID=$!; sleep 1
dbus-run-session -- "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" --datadir "$HOME/datadir" --test 18097:pw "$PROJECT" > "$OUT/app.log" 2>&1 & APID=$!
AUTH="Authorization: Basic $(printf 'test:pw' | base64)"
api() { curl -sf -H "$AUTH" "$@"; }
for i in $(seq 1 120); do api http://127.0.0.1:18097/status > "$OUT/status.json" 2>/dev/null && grep -q '"ready":true' "$OUT/status.json" && break; sleep 1; done
sleep 5
api http://127.0.0.1:18097/dialogs > "$OUT/dialogs-0.json"
api http://127.0.0.1:18097/tree > "$OUT/tree-0.json"
import -window root "$OUT/screen-0.png"
shift 3
n=1
for step in "$@"; do
    # A step is "METHOD PATH [JSON]" or "sleep N".
    if [[ $step == sleep* ]]; then sleep ${step#sleep }; continue; fi
    read -r method path body <<< "$step"
    api -X "$method" -H 'Content-Type: application/json' ${body:+-d "$body"} "http://127.0.0.1:18097$path" > "$OUT/step-$n.json"; echo "step $n rc=$?" >> "$OUT/steps.txt"
    sleep 1
    if [[ $body == *'"down"'* || $body == *'"move"'* ]]; then n=$((n+1)); continue; fi
    sleep 2
    api http://127.0.0.1:18097/dialogs > "$OUT/dialogs-$n.json"
    api http://127.0.0.1:18097/tree > "$OUT/tree-$n.json"
    import -window root "$OUT/screen-$n.png"
    n=$((n+1))
done
kill $APID; sleep 2; kill $OPID $XPID 2>/dev/null
rm -rf "$HOME"
