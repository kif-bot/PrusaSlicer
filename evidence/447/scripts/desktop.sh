#!/bin/bash
# Usage: evidence/447/desktop.sh <outdir>. Starts the desktop app headless, waits until ready,
# quits it, and counts log lines on stdout, stderr and in the log file.
set -u
L=$PWD/build/src/slic3r-app-launcher/slic3r-app-launcher
OUT=$PWD/$1; rm -rf "$OUT"; mkdir -p "$OUT"
W=/tmp/d447; rm -rf $W; mkdir -p $W/profile; cd $W
export HOME=$W/profile XDG_CONFIG_HOME=$W/profile/.config XDG_CACHE_HOME=$W/profile/.cache DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1
unset SLIC3R_LOGLEVEL
Xvfb :99 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
sleep 1; openbox & sleep 1
dbus-run-session -- "$L" --test 18080:pw > app.stdout 2> app.stderr & APID=$!
AUTH=$(printf 'test:pw' | base64)
ready=no
for i in $(seq 1 120); do curl -sf -H "Authorization: Basic $AUTH" http://127.0.0.1:18080/status | grep -q '"ready":true' && { ready=yes; break; }; sleep 1; done
curl -sf -H "Authorization: Basic $AUTH" http://127.0.0.1:18080/screenshot -o "$OUT/canvas.png"
kill $APID; sleep 3; kill $XPID 2>/dev/null
logline='^\[[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9:.]+\] \[(trace|debug|info|warning|error|critical)\]'
LOG=$(find $W/profile -name log.txt | head -1)
{
  echo "app ready: $ready"
  echo "log lines on stdout: $(grep -cE "$logline" app.stdout)"
  echo "log lines on stderr: $(grep -cE "$logline" app.stderr)"
  echo "log file shared_runtime/log.txt exists: $([ -n "$LOG" ] && echo yes || echo no)"
  echo "log lines in the log file: $([ -n "$LOG" ] && grep -cE "$logline" "$LOG" || echo 0)"
} > "$OUT/summary.txt"
cat "$OUT/summary.txt"
