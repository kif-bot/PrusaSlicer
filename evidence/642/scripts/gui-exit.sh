#!/usr/bin/env bash
# Starts the desktop app headless with a throwaway profile, waits until it is ready, closes the
# main window the way a user does (Alt+F4 through the window manager) and reports the exit code.
# Usage: gui-exit.sh <launcher binary> <output dir>
set -u
APP=$1
OUT=$2
mkdir -p "$OUT"
export HOME=$PWD/.gui-home-642
rm -rf "$HOME"
mkdir -p "$HOME"
export DISPLAY=:96 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :96 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
sleep 1
openbox & OPID=$!
sleep 1
dbus-run-session -- "$APP" --test 18096:pw > "$OUT/app-raw.log" 2>&1 & APID=$!
AUTH=$(printf 'test:pw' | base64)
READY=no
for i in $(seq 1 120); do
    if curl -sf -H "Authorization: Basic $AUTH" http://127.0.0.1:18096/status | grep -q '"ready":true'; then
        READY=yes
        break
    fi
    sleep 1
done
echo "ready: $READY"
sleep 3
CLOSES=0
for i in $(seq 1 10); do
    kill -0 $APID 2>/dev/null || break
    WIN=$(xdotool search --onlyvisible --class slic3r 2>/dev/null | tail -1)
    [ -n "$WIN" ] && xdotool windowactivate --sync "$WIN" 2>/dev/null
    xdotool key alt+F4
    CLOSES=$((CLOSES + 1))
    for j in $(seq 1 30); do kill -0 $APID 2>/dev/null || break; sleep 1; done
done
if kill -0 $APID 2>/dev/null; then
    echo "app still running after $CLOSES close requests"
    kill $APID
    wait $APID
    echo "exit code after kill: $?"
else
    wait $APID
    echo "exit code: $?"
fi
echo "close requests: $CLOSES"
kill $OPID $XPID 2>/dev/null
wait $XPID 2>/dev/null
# Keep only lines without paths for publishing: errors, warnings and the end of the log.
grep -E "\[(error|critical|warning)\]" "$OUT/app-raw.log" | sed -E 's#/[^ ]*/##g' | tail -40 > "$OUT/app-warnings.txt"
