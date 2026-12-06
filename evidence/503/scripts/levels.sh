#!/bin/bash
# Usage: levels.sh <launcher executable> <new output dir>
# Counts the log lines per level on stderr for the command line (default and overrides) and for
# the desktop app (default). Fails if a command line run fails or the desktop app never gets ready.
set -u
die() { echo "levels.sh: $*" >&2; exit 1; }
[ $# -eq 2 ] || die "usage: levels.sh <launcher executable> <new output dir>"
[ -x "$1" ] || die "$1 is not an executable"
L=$(cd "$(dirname "$1")" && pwd)/$(basename "$1") || die "cannot resolve $1"
[ -e "$2" ] && die "$2 exists, give a new directory"
mkdir -p "$2" || die "cannot create $2"
OUT=$(cd "$2" && pwd) || die "cannot enter $2"
W=$(mktemp -d) || die "cannot create a scratch directory"
[ -n "$W" ] && [ -d "$W" ] || die "cannot create a scratch directory"
XPID=; APID=
cleanup() { [ -n "$APID" ] && kill "$APID" 2>/dev/null; [ -n "$XPID" ] && kill "$XPID" 2>/dev/null; rm -rf "$W" 2>/dev/null || { sleep 2; rm -rf "$W"; }; }
trap cleanup EXIT
mkdir "$W/profile" || die "cannot create the profile directory"
cd "$W" || die "cannot enter the scratch directory"
export HOME=$W/profile XDG_CONFIG_HOME=$W/profile XDG_CACHE_HOME=$W/profile
unset SLIC3R_LOGLEVEL

printf 'solid c\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 20 0 0\nvertex 0 20 0\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 0 20 0\nvertex 0 0 20\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 0 0 20\nvertex 20 0 0\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 20 0 0\nvertex 0 0 20\nvertex 0 20 0\nendloop\nendfacet\nendsolid c\n' > tetra.stl
count() { for l in critical error warning info debug trace; do printf '%s=%s ' $l $(grep -cE "^\[[0-9-]+ [0-9:.]+\] \[$l\]" "$1"); done; }
cli() { name=$1; envv=$2; shift 2
  if [ -n "$envv" ]; then SLIC3R_LOGLEVEL=$envv "$L" --datadir datadir "$@" > $name.out 2> $name.err
  else "$L" --datadir datadir "$@" > $name.out 2> $name.err; fi
  rc=$?
  [ $rc -eq 0 ] || die "$name: exit code $rc"
  grep -q '^number_of_facets = 4$' $name.out || die "$name: no model info"
  echo "$(printf '%-48s' "${envv:+SLIC3R_LOGLEVEL=$envv }prusa-slicer $*"): $(count $name.err)" >> "$OUT/summary.txt"; }
cli default "" --info tetra.stl
cli opt3 "" --loglevel 3 --info tetra.stl
cli env3 3 --info tetra.stl
cli env3opt1 3 --loglevel 1 --info tetra.stl

# Desktop app, default level, headless start-up until it reports ready. A display and a port of
# its own, so that concurrent runs do not answer for each other.
exec 3> "$W/display"
Xvfb -displayfd 3 -screen 0 1600x1000x24 -nolisten tcp 2>/dev/null & XPID=$!
exec 3>&-
for i in $(seq 1 50); do [ -s "$W/display" ] && break; sleep 0.1; done
[ -s "$W/display" ] || die "Xvfb did not start"
export DISPLAY=:$(head -1 "$W/display") LIBGL_ALWAYS_SOFTWARE=1
openbox >/dev/null 2>&1 &
PORT=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])') \
    || die "no free port"
dbus-run-session -- "$L" --datadir datadir-gui --test "$PORT:pw" > /dev/null 2> desktop.err & APID=$!
AUTH=$(printf 'test:pw' | base64)
ready=no
for i in $(seq 1 120); do
  kill -0 "$APID" 2>/dev/null || die "the desktop app exited before it got ready"
  curl -sf -H "Authorization: Basic $AUTH" "http://127.0.0.1:$PORT/status" | grep -q '"ready":true' \
    && { ready=yes; break; }
  sleep 1
done
kill -0 "$APID" 2>/dev/null || die "the desktop app is not running"
[ $ready = yes ] || die "the desktop app did not get ready"
kill "$APID"; wait "$APID" 2>/dev/null; APID=
echo "$(printf '%-48s' "prusa-slicer (desktop app)"): $(count desktop.err)" >> "$OUT/summary.txt"
cat "$OUT/summary.txt"
