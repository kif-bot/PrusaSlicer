#!/usr/bin/env bash
# Opens a project whose text uses a font file and a preset name which is not stored, and opens the
# text tool: Revert of the font must not be offered. Then selects an installed font, and Revert must
# select the font of the text again, also after
# a new project tab is opened and the project of the text selected again. Usage: unique-preset-name.sh <out dir>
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
reverts() { api GET /tree | python3 -c "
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
    print(name, 'revert button:', ', '.join('visible=%s rendered=%s at %s %s' % (b[1], b[2], b[0][0]+b[0][2]/2, b[0][1]+b[0][3]/2) for b in row) or 'none')
"; }
reverts >> "$OUT/result.txt"
# Select the first installed font (the second item of the list) and wait for the mesh update.
read FX FY < <(awk '$1 == "ComboBox" && $5 == "Font" {print $2, $3; exit}' "$OUT/tree-text-tool.txt")
click $FX $FY; sleep 2
click $FX $(python3 -c "print($FY + 52.5)"); sleep 8
nodes > "$OUT/tree-installed.txt"; shot 2-installed-font
echo "after an installed font was selected and the mesh updated:" >> "$OUT/result.txt"
grep "^ComboBox" "$OUT/tree-installed.txt" | head -1 >> "$OUT/result.txt"
reverts > "$OUT/reverts.txt"; cat "$OUT/reverts.txt" >> "$OUT/result.txt"
# Open a new project tab and return to the project of the text, with the text tool still open.
api GET /tree | python3 -c "
import json,sys
t=json.load(sys.stdin)
def walk(n, d=0):
    r=n.get('rect'); p=n.get('props',{})
    if r and r[1] < 60:
        print(n['class'], r[0]+r[2]/2, r[1]+r[3]/2, '|', p.get('text',''), '|', ','.join(n.get('types',[])))
    for c in n.get('children',[]): walk(c, d+1)
for r in t['roots']: walk(r)" > "$OUT/tree-tabs.txt"
read TX TY < <(awk -F' [|] ' '$2 == "text" {split($1, a, " "); print a[length(a)-1], a[length(a)]; exit}' "$OUT/tree-tabs.txt")
NX=$(python3 -c "print(${TX:-0} + 78)")
if [ -n "$TX" ]; then
    click $NX $TY; sleep 5; shot 3-new-project
    click $TX $TY; sleep 5
    nodes > "$OUT/tree-returned.txt"; shot 4-returned
    echo "after a new project tab was opened and the project of the text selected again:" >> "$OUT/result.txt"
    grep "^ComboBox" "$OUT/tree-returned.txt" | head -1 >> "$OUT/result.txt"
    reverts > "$OUT/reverts.txt"; cat "$OUT/reverts.txt" >> "$OUT/result.txt"
else
    echo "project tab not found" >> "$OUT/result.txt"
fi
read RX RY < <(grep "^Font revert button: visible=True" "$OUT/reverts.txt" | awk '{print $(NF-1), $NF}')
if [ -n "$RX" ]; then
    click $RX $RY; sleep 8
    nodes > "$OUT/tree-reverted.txt"; shot 5-reverted
    echo "after Revert of the font:" >> "$OUT/result.txt"
    grep "^ComboBox" "$OUT/tree-reverted.txt" | head -1 >> "$OUT/result.txt"
fi
gui_stop
