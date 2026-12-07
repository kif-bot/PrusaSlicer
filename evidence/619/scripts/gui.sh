#!/usr/bin/env bash
# Helper: start/stop the application headless with the test server. Source it.
# Variables: BUILD, OUT, optional FONTCONFIG_FILE.
AUTH=$(printf 'test:pw' | base64)
api() { local m=$1 p=$2; shift 2; curl -s -X "$m" -H "Authorization: Basic $AUTH" -H 'Content-Type: application/json' "http://127.0.0.1:18080$p" "$@"; }
gui_start() {
    mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd); export HOME=${GUI_HOME:-$OUT/home}; mkdir -p "$HOME"
    export DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1
    Xvfb :99 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
    sleep 1; openbox & OPID=$!; sleep 1
    setsid dbus-run-session -- "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" --test 18080:pw "$@" > "$OUT/app.log" 2>&1 & APID=$!
    for i in $(seq 1 1800); do api GET /status 2>/dev/null | grep -q '"ready":true' && return 0; sleep 0.1; done
    return 1
}
gui_alive() { kill -0 $APID 2>/dev/null; }
gui_stop() { kill -- -$APID 2>/dev/null; wait $APID 2>/dev/null; kill $OPID $XPID 2>/dev/null; }
shot() { import -window root "$OUT/$1.png"; }
# Creates the profile once and marks the welcome wizard as done.
gui_seed_profile() {
    gui_start; gui_stop
    python3 - "$HOME" <<'PY'
import json, pathlib, sys
for p in pathlib.Path(sys.argv[1]).glob('.config/*/shared_runtime/PrusaSlicer.json'):
    d = json.loads(p.read_text())
    d.setdefault('app_config_settings', {})['initialized'] = True
    p.write_text(json.dumps(d, indent=1))
PY
}
