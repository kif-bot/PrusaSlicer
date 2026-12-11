#!/usr/bin/env bash
# Starts the desktop app headless with the in-app test server, then runs the command files
# evidence-639/cmd/<n>.sh in order as they appear (output in <n>.out), until cmd/STOP exists.
# Usage: gui-session.sh <datadir> [display] [port]
set -u
DATA=$1; DISP=${2:-:63}; PORT=${3:-18639}
W=$PWD; C=$W/evidence-639/cmd; mkdir -p "$C" "$DATA"; rm -f "$C/STOP"
export HOME=$W/evidence-639/home; mkdir -p "$HOME"
export DISPLAY=$DISP LIBGL_ALWAYS_SOFTWARE=1
Xvfb $DISP -screen 0 1600x1000x24 -nolisten tcp > "$C/xvfb.log" 2>&1 & XPID=$!
sleep 1; openbox > /dev/null 2>&1 & OPID=$!; sleep 1
dbus-run-session -- build/src/slic3r-app-launcher/slic3r-app-launcher --datadir "$DATA" --test $PORT:pw > "$C/app.log" 2>&1 & APID=$!
echo "pids x=$XPID o=$OPID app=$APID" > "$C/pids"
end=$((SECONDS+7000))
while [ $SECONDS -lt $end ] && [ ! -e "$C/STOP" ]; do
  for f in $(ls "$C"/*.sh 2>/dev/null | sort -V); do
    [ -e "$f.done" ] && continue
    ( cd "$W"; PORT=$PORT bash "$f" ) > "${f%.sh}.out" 2>&1
    touch "$f.done"
  done
  sleep 1
done
kill $APID 2>/dev/null; sleep 3; kill -9 $APID 2>/dev/null; kill $OPID $XPID 2>/dev/null
echo '==> Done.'
