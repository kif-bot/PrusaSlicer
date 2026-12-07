#!/usr/bin/env bash
# Opens a project whose text uses a font file and a preset name which is not stored, and opens the
# text tool: Revert of the font must not be offered. Usage: unique-preset-name.sh <out dir>
BUILD=${BUILD:-build}; OUT=$1
DIR=$(cd "$(dirname "$0")" && pwd)
. "$DIR/gui.sh"
mkdir -p "$OUT/fonts"; OUT=$(cd "$OUT" && pwd)
cp resources/fonts/NotoSans-Regular.ttf "$OUT/fonts/ProjectFont.ttf"
python3 -I "$DIR/make_project.py" "$OUT/text.3mf" "$OUT/fonts/ProjectFont.ttf" "Shared preset"
gui_seed_profile
gui_start "$OUT/text.3mf" || echo "app not ready"
sleep 8
nodes() { api GET /tree | python3 -c "
import json,sys
t=json.load(sys.stdin)
def walk(n):
    p=n.get('props',{}); r=n.get('rect')
    if r and 'ComboBox' in n.get('types', []):
        print('ComboBox', r[0]+r[2]/2, r[1]+r[3]/2, '|', n['class'], '|', p.get('current_label',''), '|', len(p.get('items',[])), 'items | enabled=%s' % n.get('enabled',''))
    elif r and p.get('text'):
        print(n['class'], r[0]+r[2]/2, r[1]+r[3]/2, '|', p.get('text',''), '| enabled=%s' % n.get('enabled',''))
    for c in n.get('children',[]): walk(c)
for r in t['roots']: walk(r)"; }
click() { api POST /mouse -d "{\"action\":\"move\",\"x\":$1,\"y\":$2}" >/dev/null; sleep 0.3; api POST /mouse -d "{\"action\":\"down\",\"x\":$1,\"y\":$2}" >/dev/null; sleep 0.3; api POST /mouse -d "{\"action\":\"up\",\"x\":$1,\"y\":$2}" >/dev/null; sleep 0.3; }
nodes > "$OUT/tree-loaded.txt"
read X Y < <(grep -m1 "| Text |" "$OUT/tree-loaded.txt" | awk '{print $2, $3}')
[ -n "$X" ] && click $X $Y && sleep 2
api POST /mouse -d '{"action":"move","x":800,"y":500}' >/dev/null
api POST /key -d '{"action":"down","key":"T"}' >/dev/null; api POST /key -d '{"action":"up","key":"T"}' >/dev/null
sleep 4
nodes > "$OUT/tree-text-tool.txt"; shot 1-text-tool
grep "^ComboBox\|^InputTextField" "$OUT/tree-text-tool.txt" | head -3 > "$OUT/result.txt"
# The revert button of a combo box is right of it, on the same row.
api GET /tree | python3 -c "
import json,sys
t=json.load(sys.stdin)
combos=[]; buttons=[]
def walk(n):
    r=n.get('rect')
    if r and 'ComboBox' in n.get('types',[]) and n['class'] in ('Font','Style'): combos.append((n['class'], r))
    if r and n['class']=='RectangleButton': buttons.append((r, n.get('visible'), n.get('rendered')))
    for c in n.get('children',[]): walk(c)
for r in t['roots']: walk(r)
for name, r in combos:
    row=[b for b in buttons if abs(b[0][1]+b[0][3]/2-(r[1]+r[3]/2))<5 and b[0][0]>r[0]+r[2]]
    print(name, 'revert button:', ', '.join('visible=%s rendered=%s' % (b[1], b[2]) for b in row) or 'none')
" >> "$OUT/result.txt"
gui_stop
