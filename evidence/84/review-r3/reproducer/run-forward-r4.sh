#!/usr/bin/env bash
# E04 review round 3 reproducer: second instances started with --single-instance (Linux, D-Bus).
# All instances run headless (Xvfb) in one D-Bus session with one throwaway profile, each with the
# in-app test server, so that an instance which does not exit can be inspected. The cases run in
# /tmp/r4/CASE, so that the paths the application shows are short and generic; the results are
# copied to OUT_DIR.
#
# Usage, from the root of a source tree with a Release build:
#   reproducer/run-forward-r4.sh OUT_DIR CASE
# CASE:
#   normal       the first instance runs; the second asks for part.stl in the same directory.
#   no-receiver  the single-instance lock is held but nobody listens on D-Bus (as while the running
#                instance starts). The second instance asks for part.stl; while it runs or after it
#                exited, a third one asks for other.stl.
#   collision    the first instance runs; the second, in a directory with part-<FF>.stl and
#                part-<U+FFFD>.stl, asks for part-<FF>.stl.
#   deleted-cwd  the first instance runs; the second, started by absolute path in a deleted
#                directory, asks for part.stl.
#   dotdot       the first instance runs; the second, in directory dir-<FF> next to part.stl,
#                asks for ../part.stl.
set -u
BUILD=${BUILD:-build-prusaslicer3-u26}
DISPLAY_NUM=${DISPLAY_NUM:-:96}
P=${PORT_BASE:-18100}   # test server ports P+1 (first), P+2 (second), P+3 (third)
P1=$((P+1)); P2=$((P+2)); P3=$((P+3))
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(pwd)
APP=$ROOT/$BUILD/src/slic3r-app-launcher/slic3r-app-launcher
DEST=$1; CASE=$2
rm -rf "$DEST"; mkdir -p "$DEST"; DEST=$(cd "$DEST" && pwd)
OUT=${RUN_ROOT:-/tmp/r4}/$CASE
rm -rf "$OUT"; mkdir -p "$OUT"; cd "$OUT"
export HOME=$OUT/home; mkdir -p "$HOME"   # throwaway profile
mkdir -p dir-a; (cd dir-a && python3 "$HERE/gen_models.py" part.stl other.stl)
FIRST_DIR=$OUT/dir-a; LOCK_ONLY=0; THIRD=0
case "$CASE" in
normal)      SECOND="cd $OUT/dir-a && exec $APP --test $P2:pw --single-instance part.stl" ;;
no-receiver) LOCK_ONLY=1; THIRD=1
             SECOND="cd $OUT/dir-a && exec $APP --test $P2:pw --single-instance part.stl"
             THIRD_CMD="cd $OUT/dir-a && exec $APP --test $P3:pw --single-instance other.stl" ;;
collision)   mkdir -p shared; (cd shared && python3 "$HERE/collision_files.py")
             SECOND="cd $OUT/shared && exec $APP --test $P2:pw --single-instance \$(printf 'part-\\377.stl')" ;;
deleted-cwd) mkdir -p dir-b
             SECOND="cd $OUT/dir-b && rmdir $OUT/dir-b && exec $APP --test $P2:pw --single-instance part.stl" ;;
dotdot)      mkdir -p "$(printf 'dir-a/dir-\377')"
             SECOND="cd \$(printf '$OUT/dir-a/dir-\\377') && exec $APP --test $P2:pw --single-instance ../part.stl" ;;
*) echo "unknown case $CASE"; exit 2 ;;
esac
echo "$SECOND" > second.sh; [ $THIRD = 1 ] && echo "$THIRD_CMD" > third.sh

export DISPLAY=$DISPLAY_NUM LIBGL_ALWAYS_SOFTWARE=1
Xvfb "$DISPLAY_NUM" -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 1; openbox > /dev/null 2>&1 & sleep 1

cat > session.sh <<INNER
#!/usr/bin/env bash
AUTH="Authorization: Basic \$(printf 'test:pw' | base64)"
api() { local port=\$1; shift; curl -sf -H "\$AUTH" "http://127.0.0.1:\$port\$1" "\${@:2}"; }
ready() { api \$1 /status > "$OUT/status-\$1.json" 2>/dev/null && grep -q '"ready":true' "$OUT/status-\$1.json"; }
get_started() { for action in move down up; do api \$1 /mouse -X POST -d '{"action":"'"\$action"'","x":755,"y":749}' > /dev/null; done; }
inspect() { # NAME PORT: what an instance which runs shows
    sleep 20; get_started \$2; sleep 2
    api \$2 /tree > "$OUT/\$1-tree.json"; api \$2 /dialogs > "$OUT/\$1-dialogs.json"
    api \$2 /screenshot -o "$OUT/\$1-canvas.png"
}
# Starts NAME with the command in NAME.sh. Waits until it exits or its test server is ready.
# A message box titled "PrusaSlicer" is captured and closed; wxWidgets' own warning about an
# argument which is not valid UTF-8 is captured and closed too.
launch() {
    local name=\$1 port=\$2
    bash "$OUT/\$name.sh" > "$OUT/\$name.log" 2>&1 & local pid=\$!
    for i in \$(seq 1 120); do
        if ! kill -0 \$pid 2>/dev/null; then wait \$pid; echo "\$name: exited with code \$? after ~\${i}s"; return; fi
        if ready \$port; then echo "\$name: started on its own (test server ready)"; eval "\${name}_PID=\$pid"; return; fi
        if id=\$(python3 "$HERE/window.py" find PrusaSlicer); then
            sleep 1; import -window \$id "$OUT/\$name-message.png"
            echo "\$name: shows a message box"; python3 "$HERE/window.py" close PrusaSlicer > /dev/null
        fi
        if id=\$(python3 "$HERE/window.py" find "app-launcher Warning"); then
            sleep 1; import -window \$id "$OUT/\$name-wx-warning.png"
            echo "\$name: wxWidgets warns about an argument"; python3 "$HERE/window.py" close "app-launcher Warning" > /dev/null
        fi
        sleep 1
    done
    echo "\$name: still running after 120 s"; eval "\${name}_PID=\$pid"
}
cd "$FIRST_DIR"
"$APP" --test $P1:pw > "$OUT/first.log" 2>&1 & APID=\$!
for i in \$(seq 1 180); do ready $P1 && break; sleep 1; done
echo "first: ready"
get_started $P1; sleep 5
if [ $LOCK_ONLY = 1 ]; then
    LOCK=\$(find "$HOME" -name '*.lock' -path '*cache*' | head -1)
    kill \$APID; wait \$APID
    python3 -c 'import fcntl, sys, time; f = open(sys.argv[1], "w"); fcntl.lockf(f, fcntl.LOCK_EX | fcntl.LOCK_NB); time.sleep(900)' "\$LOCK" & LPID=\$!
    sleep 1; echo "lock: held by a process which does not listen"
fi
second_PID=; third_PID=
launch second $P2
if [ $THIRD = 1 ]; then sleep 10; launch third $P3; fi
sleep 20   # loading runs in jobs
[ -n "\$second_PID" ] && inspect second $P2
[ -n "\$third_PID" ] && inspect third $P3
if [ $LOCK_ONLY = 0 ]; then inspect first $P1; fi
kill \$APID \$second_PID \$third_PID \${LPID:-} 2>/dev/null; sleep 3
INNER
chmod +x session.sh
dbus-run-session -- "$OUT/session.sh" | tee "$OUT/session.txt"
kill "$XPID" 2>/dev/null
for name in first second third; do
    [ -f "$OUT/$name.log" ] || continue
    echo "== $name instance, log:"; python3 "$HERE/opened_paths.py" "$OUT/$name.log"
    if [ -f "$OUT/$name-tree.json" ]; then
        echo "== $name instance, models and tabs:"; python3 "$HERE/summarize_tree.py" "$OUT/$name-tree.json"
    fi
done | tee "$OUT/summary.txt"
cp "$OUT"/*.png "$OUT"/*.json "$OUT"/session.txt "$OUT"/summary.txt "$DEST"/ 2>/dev/null
