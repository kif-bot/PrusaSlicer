#!/usr/bin/env bash
# Opens a project with a per-glyph text across a cylinder lying on the bed, opens the text tool, selects
# the first installed font and takes screenshots along the axis of the cylinder.
# The first installed font must differ from the font of the text.
# Usage: curved-per-glyph.sh <out dir> <font file of the text>
BUILD=${BUILD:-build}; OUT=$1; FONT=$2
DIR=$(cd "$(dirname "$0")" && pwd)
. "$DIR/gui.sh"
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
CURVED=1 TEXT=Curved python3 -I "$DIR/make_project.py" "$OUT/text.3mf" "$FONT"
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
key() { api POST /key -d "{\"action\":\"down\",\"key\":\"$1\"}" >/dev/null; api POST /key -d "{\"action\":\"up\",\"key\":\"$1\"}" >/dev/null; }
nodes > "$OUT/tree-loaded.txt"
read X Y < <(grep -m1 "| Text |" "$OUT/tree-loaded.txt" | awk '{print $2, $3}')
[ -n "$X" ] && click $X $Y && sleep 2
api POST /mouse -d '{"action":"move","x":800,"y":500}' >/dev/null
key 3; sleep 1   # front view along the axis of the cylinder
for i in 1 2 3 4 5 6; do api POST /mouse -d '{"action":"wheel","x":903,"y":482,"delta":1}' >/dev/null; sleep 0.3; done
key T; sleep 4
nodes > "$OUT/tree-text-tool.txt"; shot 1-text-tool
read FX FY < <(awk '$1 == "ComboBox" && $5 == "Font" {print $2, $3; exit}' "$OUT/tree-text-tool.txt")
click $FX $FY; sleep 2
# The row of the first installed font, after the row of an unlisted font of the text.
ROW=$(api GET /tree | python3 -c "
import json,sys
def walk(n):
    p=n.get('props',{})
    if 'ComboBox' in n.get('types', []) and n.get('class') == 'Font':
        items=p.get('items',[]); print(1 if items and items[0] == p.get('current_label') and items[0] != items[1] and len(items) > 46 else 0); sys.exit()
    for c in n.get('children',[]): walk(c)
for r in json.load(sys.stdin)['roots']: walk(r)")
IY=$(python3 -c "print($FY + 25.5 + 27 * ${ROW:-0})")
click $FX $IY; sleep 8
nodes > "$OUT/tree-installed.txt"; shot 2-installed-font
grep "^ComboBox" "$OUT/tree-installed.txt" | head -2 > "$OUT/result.txt"
if gui_alive && api GET /status >/dev/null; then echo "application running" >> "$OUT/result.txt"; else echo "application not running" >> "$OUT/result.txt"; fi
gui_stop
