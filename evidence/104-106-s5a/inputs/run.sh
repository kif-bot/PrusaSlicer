#!/usr/bin/env bash
# Usage: run.sh <build dir> <out dir> <scenario.py> [scenario arguments]
# Starts the application headless with the test server and runs the scenario against it.
# A new profile (HOME under the out dir) is made first, with the welcome wizard marked as done;
# with KEEP_HOME=1 the profile of an earlier run is kept.
BUILD=$1; OUT=$2; SCENARIO=$3; shift 3
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
export HOME=$OUT/../profile
export DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1
AUTH=$(printf 'test:pw' | base64)
start_app() {
    Xvfb :99 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
    sleep 1; openbox & OPID=$!; sleep 1
    setsid dbus-run-session -- "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" --test 18080:pw >> "$OUT/app.log" 2>&1 & APID=$!
    ready=""
    for i in $(seq 1 1800); do
        curl -s -H "Authorization: Basic $AUTH" http://127.0.0.1:18080/status 2>/dev/null | grep -q '"ready":true' && { ready=1; break; }
        sleep 0.1
    done
    echo "ready=$ready"
}
stop_app() { kill -- -$APID 2>/dev/null; wait $APID 2>/dev/null; kill $OPID $XPID 2>/dev/null; wait $XPID 2>/dev/null; sleep 1; }
if [ -z "${KEEP_HOME:-}" ]; then
    rm -rf "$HOME"; mkdir -p "$HOME"
    start_app; sleep 3; stop_app
    python3 - "$HOME" <<'PY'
import json, pathlib, sys
for p in pathlib.Path(sys.argv[1]).glob('.config/*/shared_runtime/PrusaSlicer.json'):
    d = json.loads(p.read_text())
    d.setdefault('app_config_settings', {})['initialized'] = True
    p.write_text(json.dumps(d, indent=1))
    print("seeded", p.name)
PY
fi
start_app
cd "$OUT" && PYTHONPATH="$HERE" python3 "$HERE/$SCENARIO" "$OUT" "$@"; rc=$?
stop_app
exit $rc
