#!/usr/bin/env bash
# Usage: run.sh <build dir> <profile dir> <out dir> <scenario.py> [scenario arguments]
# Starts the application headless with the test server, with HOME and XDG_CONFIG_HOME in the
# throwaway <profile dir> (so the 3.0 data directory and the search for 2.x data directories see
# only that folder), and runs the scenario against it. The profile is kept between runs.
BUILD=$1; PROFILE=$2; OUT=$3; SCENARIO=$4; shift 4
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT" "$PROFILE"; OUT=$(cd "$OUT" && pwd); PROFILE=$(cd "$PROFILE" && pwd)
export HOME=$PROFILE XDG_CONFIG_HOME=$PROFILE/.config
export DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1
AUTH=$(printf 'test:pw' | base64)
Xvfb :99 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
sleep 1; openbox & OPID=$!; sleep 1
setsid dbus-run-session -- "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" --test 18080:pw >> "$OUT/app.log" 2>&1 & APID=$!
ready=""
for i in $(seq 1 1800); do
    curl -s -H "Authorization: Basic $AUTH" http://127.0.0.1:18080/status 2>/dev/null | grep -q '"ready":true' && { ready=1; break; }
    sleep 0.1
done
echo "ready=$ready"
cd "$OUT" && PYTHONPATH="$HERE" python3 "$HERE/$SCENARIO" "$OUT" "$@"; rc=$?
kill -- -$APID 2>/dev/null; wait $APID 2>/dev/null; kill $OPID $XPID 2>/dev/null; wait $XPID 2>/dev/null; sleep 1
exit $rc
