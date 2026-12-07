#!/usr/bin/env bash
# With no installed font (fontconfig lists none), opens a project whose text uses a font file, opens
# the text tool, removes the font file, selects a font of the list which does not open, and edits the
# text. Usage: moved-font-no-installed-font.sh <out dir>
BUILD=${BUILD:-build}; OUT=$1
DIR=$(cd "$(dirname "$0")" && pwd)
. "$DIR/gui.sh"
mkdir -p "$OUT/fonts"; OUT=$(cd "$OUT" && pwd)
cp resources/fonts/NotoSans-Regular.ttf "$OUT/fonts/MovedFont.ttf"
python3 -I "$DIR/make_project.py" "$OUT/text.3mf" "$OUT/fonts/MovedFont.ttf"
mkdir -p "$OUT/fc-cache"
cat > "$OUT/fonts.conf" <<XML
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig><cachedir>$OUT/fc-cache</cachedir></fontconfig>
XML
export FONTCONFIG_FILE="$OUT/fonts.conf"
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
echo "fontconfig fonts: $(fc-list | wc -l)" > "$OUT/result.txt"
grep "^ComboBox" "$OUT/tree-text-tool.txt" | head -1 >> "$OUT/result.txt"
rm "$OUT/fonts/MovedFont.ttf"
read FX FY < <(awk '$1 == "ComboBox" && $5 == "Font" {print $2, $3; exit}' "$OUT/tree-text-tool.txt")
click $FX $FY; sleep 2
shot 2-font-list
# The second item of the list is the first font of the list after the font file.
IY=$(python3 -c "print($FY + 52.5)")
click $FX $IY; sleep 4
nodes > "$OUT/tree-selected.txt"; shot 3-font-selected
echo "after a font of the list was selected:" >> "$OUT/result.txt"
grep "^ComboBox\|^InputTextField" "$OUT/tree-selected.txt" | head -3 >> "$OUT/result.txt"
read X Y < <(grep -m1 "^InputTextField" "$OUT/tree-selected.txt" | awk '{print $2, $3}')
[ -n "$X" ] && click $X $Y && sleep 1
api POST /key -d '{"action":"down","key":"End"}' >/dev/null; api POST /key -d '{"action":"up","key":"End"}' >/dev/null
api POST /text -d '{"text":" edited"}' >/dev/null
sleep 6
nodes > "$OUT/tree-edited.txt"; shot 4-edited
grep -m1 "^InputTextField" "$OUT/tree-edited.txt" >> "$OUT/result.txt"
if gui_alive && api GET /status >/dev/null; then echo "application running" >> "$OUT/result.txt"; else echo "application not running" >> "$OUT/result.txt"; fi
gui_stop
