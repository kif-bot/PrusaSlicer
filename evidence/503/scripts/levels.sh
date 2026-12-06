#!/bin/bash
# Usage: evidence/503/levels.sh <new output dir>. Run from the root of a build checkout.
# Counts the log lines per level on stderr for the command line (default and overrides) and for
# the desktop app (default). Fails if a command line run fails or the desktop app never gets ready.
set -u
L=$(ls "$PWD"/build*/src/slic3r-app-launcher/slic3r-app-launcher 2>/dev/null | head -1)
[ -x "$L" ] || { echo "launcher not found" >&2; exit 1; }
[ $# -eq 1 ] || { echo "usage: $0 <new output dir>" >&2; exit 1; }
[ -e "$1" ] && { echo "$1 exists, give a new directory" >&2; exit 1; }
mkdir -p "$1" && OUT=$(cd "$1" && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/profile"; cd "$W"
export HOME=$W/profile XDG_CONFIG_HOME=$W/profile XDG_CACHE_HOME=$W/profile; unset SLIC3R_LOGLEVEL
printf 'solid c\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 20 0 0\nvertex 0 20 0\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 0 20 0\nvertex 0 0 20\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 0 0 20\nvertex 20 0 0\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 20 0 0\nvertex 0 0 20\nvertex 0 20 0\nendloop\nendfacet\nendsolid c\n' > tetra.stl
count() { for l in critical error warning info debug trace; do printf '%s=%s ' $l $(grep -cE "^\[[0-9-]+ [0-9:.]+\] \[$l\]" "$1"); done; }
cli() { name=$1; envv=$2; shift 2
  if [ -n "$envv" ]; then SLIC3R_LOGLEVEL=$envv "$L" --datadir datadir "$@" > $name.out 2> $name.err
  else "$L" --datadir datadir "$@" > $name.out 2> $name.err; fi
  rc=$?
  grep -q '^number_of_facets = 4$' $name.out || { echo "$name: no model info (exit $rc)" >&2; exit 1; }
  [ $rc -eq 0 ] || { echo "$name: exit code $rc" >&2; exit 1; }
  echo "$(printf '%-48s' "${envv:+SLIC3R_LOGLEVEL=$envv }prusa-slicer $*"): $(count $name.err)" >> "$OUT/summary.txt"; }
cli default "" --info tetra.stl
cli opt3 "" --loglevel 3 --info tetra.stl
cli env3 3 --info tetra.stl
cli env3opt1 3 --loglevel 1 --info tetra.stl
# Desktop app, default level, headless start-up until it reports ready.
export DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :99 -screen 0 1600x1000x24 -nolisten tcp 2>/dev/null & XPID=$!
sleep 1; openbox >/dev/null 2>&1 & sleep 1
dbus-run-session -- "$L" --datadir datadir-gui --test 18080:pw > /dev/null 2> desktop.err & APID=$!
AUTH=$(printf 'test:pw' | base64)
ready=no
for i in $(seq 1 120); do
  curl -sf -H "Authorization: Basic $AUTH" http://127.0.0.1:18080/status | grep -q '"ready":true' && { ready=yes; break; }
  sleep 1
done
kill $APID; sleep 3; kill $XPID 2>/dev/null
[ $ready = yes ] || { echo "desktop app did not get ready" >&2; exit 1; }
echo "$(printf '%-48s' "prusa-slicer (desktop app)"): $(count desktop.err)" >> "$OUT/summary.txt"
cat "$OUT/summary.txt"
