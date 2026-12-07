#!/usr/bin/env bash
# Opens a project whose text uses the surface but has only a modifier next to it, opens the text tool
# and edits the text. Usage: surface-without-part.sh <out dir>
BUILD=${BUILD:-build}; OUT=$1
. "$(dirname "$0")/gui.sh"
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
python3 -I "$(dirname "$0")/make_project.py" "$OUT/text-with-modifier.3mf" "$(pwd)/resources/fonts/NotoSans-Regular.ttf"
gui_seed_profile
gui_start "$OUT/text-with-modifier.3mf" || echo "app not ready"
sleep 8
nodes() { api GET /tree | python3 -c "
import json,sys
t=json.load(sys.stdin)
def walk(n):
    p=n.get('props',{}); r=n.get('rect')
    if r and (p.get('text') or n['class'] in ('ToolBarButton',)):
        print(n['class'], r[0]+r[2]/2, r[1]+r[3]/2, '|', p.get('text',''), p.get('tooltip',''))
    for c in n.get('children',[]): walk(c)
for r in t['roots']: walk(r)"; }
click() { api POST /mouse -d "{\"action\":\"move\",\"x\":$1,\"y\":$2}" >/dev/null; api POST /mouse -d "{\"action\":\"down\",\"x\":$1,\"y\":$2}" >/dev/null; api POST /mouse -d "{\"action\":\"up\",\"x\":$1,\"y\":$2}" >/dev/null; }
nodes > "$OUT/tree-loaded.txt"; shot loaded
read X Y < <(grep -m1 "| Text *$" "$OUT/tree-loaded.txt" | awk '{print $2, $3}')
[ -n "$X" ] && click $X $Y && sleep 2
nodes > "$OUT/tree-selected.txt"; shot selected
api POST /mouse -d '{"action":"move","x":800,"y":500}' >/dev/null
api POST /key -d '{"action":"down","key":"T"}' >/dev/null; api POST /key -d '{"action":"up","key":"T"}' >/dev/null
sleep 4
nodes > "$OUT/tree-text-tool.txt"; shot text-tool
# Edit the text: every change updates the text volume.
read X Y < <(grep -m1 "InputTextMultiline\|TextEditor" "$OUT/tree-text-tool.txt" | awk '{print $2, $3}')
[ -z "$X" ] && read X Y < <(awk '$0 ~ /\| Text *$/ && $2 > 1300 {print $2, $3; exit}' "$OUT/tree-text-tool.txt")
echo "editor at $X $Y" > "$OUT/result.txt"
[ -n "$X" ] && click $X $Y && sleep 1
api POST /text -d '{"text":" edited"}' >/dev/null
sleep 6
if gui_alive && api GET /status >/dev/null; then
    echo "application running after the text was edited" | tee -a "$OUT/result.txt"
else
    echo "application not running after the text was edited" | tee -a "$OUT/result.txt"
    grep -m3 -A3 "Assertion failed" "$OUT/app.log" >> "$OUT/result.txt"
fi
nodes > "$OUT/tree-edited.txt"; shot edited
gui_stop
