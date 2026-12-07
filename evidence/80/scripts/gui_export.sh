#!/usr/bin/env bash
# Exports the G-code of a project from the desktop app, headless (Xvfb, Mesa llvmpipe), through the
# in-app test server: opens the project given on the command line, answers the save dialog and
# presses Ctrl+G.
# Usage: gui_export.sh <build dir> <project.3mf> <output.gcode> <work dir>
set -u
BUILD=$1; PROJECT=$2; OUTPUT=$3; WORK=$4
mkdir -p "$WORK"
export HOME=$WORK/home; mkdir -p "$HOME"
export DISPLAY=:98 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :98 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
sleep 1; openbox >/dev/null 2>&1 & OPID=$!
sleep 1
dbus-run-session -- "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" ${DATADIR:+--datadir "$DATADIR"} --test 18081:pw "$PROJECT" > "$WORK/app.log" 2>&1 & APID=$!
AUTH="Authorization: Basic $(printf 'test:pw' | base64)"
api() { curl -sf -H "$AUTH" "$@"; }
for i in $(seq 1 120); do api http://127.0.0.1:18081/status > "$WORK/status.json" && grep -q '"ready":true' "$WORK/status.json" && break; sleep 1; done
cat "$WORK/status.json"; echo
sleep 5
api http://127.0.0.1:18081/screenshot -o "$WORK/start.png"
# Go through the first-start wizard: click Skip or its primary button (Get started, Continue, ...)
# until it is closed.
for step in 1 2 3 4 5 6 7 8; do
  api http://127.0.0.1:18081/tree > "$WORK/tree-$step.json"
  POS=$(python3 -I - "$WORK/tree-$step.json" <<'PY'
import json,sys
def walk(n):
    if isinstance(n,dict):
        if n.get("class") in ("NavigationPrimaryButton","NavigationSecondaryButton") and n.get("visible") and n.get("enabled"):
            yield n
        for v in n.get("children",[]) + n.get("roots",[]): yield from walk(v)
    elif isinstance(n,list):
        for v in n: yield from walk(v)
t=json.load(open(sys.argv[1]))
buttons=list(walk(t))
# Skip the optional steps (sign-in), otherwise go on.
buttons.sort(key=lambda n: (n.get("props") or {}).get("label")!="Skip")
buttons=[n for n in buttons if n["class"]=="NavigationPrimaryButton" or (n.get("props") or {}).get("label")=="Skip"]
for n in buttons:
    x,y,w,h=n["rect"]
    print(int(x+w/2),int(y+h/2),(n.get("props") or {}).get("label","").replace(" ","_")); break
PY
)
  [ -z "$POS" ] && break
  echo "wizard step $step: $POS"
  set -- $POS
  for a in move down up; do api -X POST -H 'Content-Type: application/json' -d "{\"action\":\"$a\",\"x\":$1,\"y\":$2}" http://127.0.0.1:18081/mouse > /dev/null; done
  sleep 2
done
api http://127.0.0.1:18081/screenshot -o "$WORK/after-wizard.png"
api http://127.0.0.1:18081/dialogs > "$WORK/dialogs-start.json"; cat "$WORK/dialogs-start.json"; echo
api -X POST -H 'Content-Type: application/json' -d "{\"answers\":[{\"kind\":\"file\",\"paths\":[\"$OUTPUT\"]}]}" http://127.0.0.1:18081/dialogs/answers; echo
# Slice, then export with the same button of the sidebar.
click_class() {
  api http://127.0.0.1:18081/tree > "$WORK/tree-$1.json"
  local pos
  pos=$(python3 -I - "$WORK/tree-$1.json" "$1" <<'PY'
import json,sys
def walk(n):
    if isinstance(n,dict):
        if n.get("class")==sys.argv[2] and n.get("visible") and n.get("enabled"): yield n
        for v in n.get("children",[]) + n.get("roots",[]): yield from walk(v)
for n in walk(json.load(open(sys.argv[1]))):
    x,y,w,h=n["rect"]; print(int(x+w/2),int(y+h/2),(n.get("props") or {}).get("label","").replace(" ","_")); break
PY
)
  echo "$1: $pos"
  [ -z "$pos" ] && return 1
  set -- $pos
  for a in move down up; do api -X POST -H 'Content-Type: application/json' -d "{\"action\":\"$a\",\"x\":$1,\"y\":$2}" http://127.0.0.1:18081/mouse > /dev/null; done
}
click_class SliceButton
for i in $(seq 1 120); do
  sleep 2
  api http://127.0.0.1:18081/tree > "$WORK/tree-wait.json"
  grep -q '"label":"Export"' "$WORK/tree-wait.json" && break
done
api http://127.0.0.1:18081/screenshot -o "$WORK/sliced.png"
python3 -I - "$WORK/tree-wait.json" <<'PY' > "$WORK/sliced-buttons.txt"
import json,sys
def walk(n):
    if isinstance(n,dict):
        pr=n.get("props") or {}
        if n.get("visible") and pr.get("label"): print(n["class"], repr(pr["label"]), n["rect"], n.get("enabled"))
        for v in n.get("children",[]) + n.get("roots",[]): walk(v)
walk(json.load(open(sys.argv[1])))
PY
EXPORT_CLASS=$(grep -E "^[A-Za-z]+ 'Export' " "$WORK/sliced-buttons.txt" | head -1 | cut -d' ' -f1)
echo "export button: $EXPORT_CLASS"
click_class "${EXPORT_CLASS:-SliceButton}"
for i in $(seq 1 180); do [ -s "$OUTPUT" ] && grep -q "thumbnail end\|; prusaslicer_config = end" "$OUTPUT" 2>/dev/null && break; sleep 1; done
sleep 3
api http://127.0.0.1:18081/screenshot -o "$WORK/end.png"
api http://127.0.0.1:18081/dialogs > "$WORK/dialogs-end.json"; cat "$WORK/dialogs-end.json"; echo
ls -la "$OUTPUT" 2>&1
kill $APID 2>/dev/null; sleep 2; kill -9 $APID 2>/dev/null; kill $OPID $XPID 2>/dev/null
