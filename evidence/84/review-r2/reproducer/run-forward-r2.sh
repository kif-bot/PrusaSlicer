#!/usr/bin/env bash
# E04 review round 2 reproducer: a second instance started with --single-instance asks the running
# one to open a file (Linux, D-Bus). Both run headless (Xvfb) in one D-Bus session with one
# throwaway profile. Both are started with the in-app test server, so that a second instance which
# does not exit can be observed too.
#
# Usage, from the root of a source tree with a Release build:
#   evidence/reproducer/run-forward-r2.sh OUT_DIR CASE
# CASE:
#   collision    both run in a directory with part-<FF>.stl (20 mm cube) and part-<U+FFFD>.stl
#                (30 mm cube); the second one asks for part-<FF>.stl.
#   deleted-cwd  the first instance runs in dir-a, which has part.stl. The second one is started by
#                its absolute path in dir-b, which is deleted before, and asks for part.stl.
#   no-receiver  the single-instance lock is held, but no instance listens on D-Bus (as while the
#                running instance starts, or when it is another build on Windows); the second
#                instance asks for part.stl. The first instance is used only to create the lock
#                file and is closed before.
set -u
BUILD=${BUILD:-build-prusaslicer3-u26}
PORT=${PORT:-18091}
PORT2=${PORT2:-18092}
DISPLAY_NUM=${DISPLAY_NUM:-:97}
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(pwd)
APP=$ROOT/$BUILD/src/slic3r-app-launcher/slic3r-app-launcher
OUT=$1; CASE=$2
rm -rf "$OUT"; mkdir -p "$OUT"; cd "$OUT"; OUT=$PWD
export HOME=$OUT/.gui-home; mkdir -p "$HOME"   # throwaway profile

case "$CASE" in
collision)
    mkdir -p shared; (cd shared && python3 "$HERE/collision_files.py")
    FIRST_DIR=$OUT/shared
    cat > "$OUT/second.sh" <<S2
cd "$OUT/shared" && exec "$APP" --test $PORT2:pw --single-instance "\$(printf 'part-\\377.stl')"
S2
    ;;
deleted-cwd)
    mkdir -p dir-a dir-b; (cd dir-a && python3 "$HERE/gen_models.py" part.stl)
    FIRST_DIR=$OUT/dir-a
    cat > "$OUT/second.sh" <<S2
cd "$OUT/dir-b" && rmdir "$OUT/dir-b" && exec "$APP" --test $PORT2:pw --single-instance part.stl
S2
    ;;
no-receiver)
    mkdir -p dir-a; (cd dir-a && python3 "$HERE/gen_models.py" part.stl)
    FIRST_DIR=$OUT/dir-a
    cat > "$OUT/second.sh" <<S2
cd "$OUT/dir-a" && exec "$APP" --test $PORT2:pw --single-instance part.stl
S2
    ;;
*) echo "unknown case $CASE"; exit 2;;
esac
NO_RECEIVER=0; [ "$CASE" = no-receiver ] && NO_RECEIVER=1

export DISPLAY=$DISPLAY_NUM LIBGL_ALWAYS_SOFTWARE=1
Xvfb "$DISPLAY_NUM" -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 1; openbox > /dev/null 2>&1 & sleep 1

cat > "$OUT/session.sh" <<INNER
#!/usr/bin/env bash
AUTH="Authorization: Basic \$(printf 'test:pw' | base64)"
api() { local port=\$1; shift; curl -sf -H "\$AUTH" "http://127.0.0.1:\$port\$1" "\${@:2}"; }
ready() { api \$1 /status > "$OUT/status-\$1.json" 2>/dev/null && grep -q '"ready":true' "$OUT/status-\$1.json"; }
get_started() { # "Get started" of the welcome dialog of a fresh profile
    for action in move down up; do
        api \$1 /mouse -X POST -d '{"action":"'"\$action"'","x":755,"y":749}' > /dev/null
    done
}
cd "$FIRST_DIR"
"$APP" --test "$PORT:pw" > "$OUT/first.log" 2>&1 & APID=\$!
for i in \$(seq 1 180); do ready $PORT && break; sleep 1; done
echo "first instance: \$(cat "$OUT/status-$PORT.json")"
get_started $PORT
sleep 5
if [ $NO_RECEIVER = 1 ]; then
    LOCK=\$(find "$HOME" -name '*.lock' -path '*cache*' | head -1)
    echo "lock file: \${LOCK##*/}"
    kill \$APID; wait \$APID
    python3 -c 'import fcntl, sys, time; f = open(sys.argv[1], "w"); fcntl.lockf(f, fcntl.LOCK_EX | fcntl.LOCK_NB); print("lock held"); sys.stdout.flush(); time.sleep(600)' "\$LOCK" & LPID=\$!
    sleep 1
fi
bash "$OUT/second.sh" > "$OUT/second.log" 2>&1 & SPID=\$!
for i in \$(seq 1 120); do
    kill -0 \$SPID 2>/dev/null || break
    ready $PORT2 && break
    # wxWidgets warns about an argument which is not valid UTF-8 before the application starts
    # (a modal message box, the test server does not run yet): screenshot it and close it.
    if [ \$i = 15 ]; then
        import -window root "$OUT/second-startup.png" 2>/dev/null
        python3 "$HERE/close_window.py" "app-launcher Warning"
    fi
    sleep 1
done
if kill -0 \$SPID 2>/dev/null; then
    echo "second instance: still running, \$(cat "$OUT/status-$PORT2.json" 2>/dev/null)"
    sleep 20   # loading runs in jobs
    get_started $PORT2
    sleep 2
    api $PORT2 /tree > "$OUT/second-tree.json"
    api $PORT2 /dialogs > "$OUT/second-dialogs.json"
    api $PORT2 /screenshot -o "$OUT/second-canvas.png"; echo "second canvas screenshot rc=\$?"
    kill \$SPID 2>/dev/null
else
    wait \$SPID; echo "second instance: exited with code \$?"
    sleep 20   # loading runs in jobs
fi
sleep 2
if [ $NO_RECEIVER = 1 ]; then
    kill \$LPID 2>/dev/null
else
    api $PORT /tree > "$OUT/first-tree.json"
    api $PORT /dialogs > "$OUT/first-dialogs.json"
    api $PORT /screenshot -o "$OUT/first-canvas.png"; echo "first canvas screenshot rc=\$?"
    kill \$APID 2>/dev/null; sleep 3
fi
INNER
chmod +x "$OUT/session.sh"
dbus-run-session -- "$OUT/session.sh"
kill "$XPID" 2>/dev/null
if [ -f "$OUT/first-tree.json" ]; then
    echo "== first instance (running before)"
    python3 "$HERE/summarize_tree.py" "$OUT/first-tree.json"
    echo "log:"; python3 "$HERE/opened_paths.py" "$OUT/first.log"
    echo "dialogs:"; cat "$OUT/first-dialogs.json"; echo
fi
if [ -f "$OUT/second-tree.json" ]; then
    echo "== second instance (started on its own)"
    python3 "$HERE/summarize_tree.py" "$OUT/second-tree.json"
    echo "log:"; python3 "$HERE/opened_paths.py" "$OUT/second.log"
    echo "dialogs:"; cat "$OUT/second-dialogs.json"; echo
fi
