#!/usr/bin/env bash
# E04 review round 1 reproducer: a second instance started with --single-instance forwards its
# files to the running one over D-Bus (Linux). Both run headless (Xvfb) in one D-Bus session with
# one throwaway profile; the running instance is observed through the in-app test server.
#
# Usage, from the root of a source tree with a Release build:
#   evidence-4r2/reproducer/run-forward.sh OUT_DIR CASE
# CASE:
#   startup      first.3mf on the command line of the first instance, second.3mf forwarded as soon
#                as the first instance listens, while it is still starting.
#   other-dir    the first instance runs in dir-a, which has its own project.3mf; the second one runs
#                in dir-b and asks for project.3mf, which does not exist there.
#   semicolon    both run in a directory named "prints;2026", the second one forwards part.stl.
#   option-value the second one gets "--printer-profile draft.3mf project.3mf": only project.3mf is
#                an input file, draft.3mf is the value of an option.
set -u
BUILD=${BUILD:-build-prusaslicer3-u26}
PORT=${PORT:-18091}
DISPLAY_NUM=${DISPLAY_NUM:-:97}
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(pwd)
APP=$ROOT/$BUILD/src/slic3r-app-launcher/slic3r-app-launcher
OUT=$1; CASE=$2
rm -rf "$OUT"; mkdir -p "$OUT"; cd "$OUT"; OUT=$PWD
export HOME=$OUT/.gui-home; mkdir -p "$HOME"   # throwaway profile

project() { # project NAME.3mf OBJECT.stl
    python3 "$HERE/gen_models.py" "$2"
    "$APP" --export-3mf --output "$1" "$2" > /dev/null 2>&1 || echo "3MF export of $1 failed"
    rm -f "$2"
}

FIRST_DIR=$OUT; SECOND_DIR=$OUT; FIRST_ARGS=(); SECOND_ARGS=(); EARLY=0
case "$CASE" in
startup)
    project first.3mf alpha.stl; project second.3mf beta.stl
    FIRST_ARGS=(first.3mf); SECOND_ARGS=(second.3mf); EARLY=1;;
other-dir)
    mkdir -p dir-a dir-b; (cd dir-a && project project.3mf receiver.stl)
    FIRST_DIR=$OUT/dir-a; SECOND_DIR=$OUT/dir-b; SECOND_ARGS=(project.3mf);;
semicolon)
    mkdir -p "prints;2026"; (cd "prints;2026" && python3 "$HERE/gen_models.py" part.stl)
    FIRST_DIR="$OUT/prints;2026"; SECOND_DIR="$OUT/prints;2026"; SECOND_ARGS=(part.stl);;
option-value)
    project draft.3mf draft.stl; project project.3mf boxed.stl
    SECOND_ARGS=(--printer-profile draft.3mf project.3mf);;
*) echo "unknown case $CASE"; exit 2;;
esac

export DISPLAY=$DISPLAY_NUM LIBGL_ALWAYS_SOFTWARE=1
Xvfb "$DISPLAY_NUM" -screen 0 1600x1000x24 -nolisten tcp > /dev/null 2>&1 & XPID=$!
sleep 1; openbox > /dev/null 2>&1 & sleep 1

cat > "$OUT/session.sh" <<INNER
#!/usr/bin/env bash
AUTH="Authorization: Basic \$(printf 'test:pw' | base64)"
api() { curl -sf -H "\$AUTH" "http://127.0.0.1:$PORT\$1" "\${@:2}"; }
listening() {
    dbus-send --session --print-reply --dest=org.freedesktop.DBus /org/freedesktop/DBus \
        org.freedesktop.DBus.ListNames 2>/dev/null | grep -q 'prusaslicer.BroadcastListener'
}
forward() {
    (cd "$SECOND_DIR" && "$APP" --single-instance ${SECOND_ARGS[*]@Q} > "$OUT/second.log" 2>&1)
    echo "second instance exit \$? at status: \$(api /status 2>/dev/null || echo not-ready)"
}
cd "$FIRST_DIR"
"$APP" --test "$PORT:pw" ${FIRST_ARGS[*]@Q} > "$OUT/first.log" 2>&1 & APID=\$!
for i in \$(seq 1 300); do listening && break; sleep 0.1; done
[ $EARLY = 1 ] && forward
for i in \$(seq 1 180); do
    api /status > "$OUT/status.json" 2>/dev/null && grep -q '"ready":true' "$OUT/status.json" && break
    sleep 1
done
echo "status: \$(cat "$OUT/status.json")"
sleep 10
[ $EARLY = 0 ] && forward
sleep 20   # loading runs in jobs
for action in move down up; do   # "Get started" of the welcome dialog of a fresh profile
    api /mouse -X POST -d '{"action":"'"\$action"'","x":755,"y":749}' > /dev/null
done
sleep 2
api /tree > "$OUT/tree.json"
api /screenshot -o "$OUT/canvas.png"; echo "canvas screenshot rc=\$?"
kill \$APID 2>/dev/null; sleep 3
INNER
chmod +x "$OUT/session.sh"
dbus-run-session -- "$OUT/session.sh"
kill "$XPID" 2>/dev/null
python3 "$HERE/summarize_tree.py" "$OUT/tree.json"
