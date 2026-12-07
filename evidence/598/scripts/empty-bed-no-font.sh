#!/usr/bin/env bash
# Creates a text on an empty bed with no installed font (fontconfig lists none) and edits it.
# Usage: empty-bed-no-font.sh <out dir>
BUILD=${BUILD:-build}; OUT=$1
DIR=$(cd "$(dirname "$0")" && pwd)
. "$DIR/gui.sh"
mkdir -p "$OUT/fc-cache"; OUT=$(cd "$OUT" && pwd)
cat > "$OUT/fonts.conf" <<XML
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig><cachedir>$OUT/fc-cache</cachedir></fontconfig>
XML
export FONTCONFIG_FILE="$OUT/fonts.conf"
echo "fontconfig fonts: $(fc-list | wc -l)" > "$OUT/result.txt"
nodes() { api GET /tree | python3 -c "
import json,sys
t=json.load(sys.stdin)
def walk(n):
    p=n.get('props',{}); r=n.get('rect')
    if r and p.get('text'):
        print(n['class'], r[0]+r[2]/2, r[1]+r[3]/2, '|', p.get('text',''), '| enabled=%s' % p.get('enabled',''))
    for c in n.get('children',[]): walk(c)
for r in t['roots']: walk(r)"; }
click() { api POST /mouse -d "{\"action\":\"move\",\"x\":$1,\"y\":$2}" >/dev/null; sleep 0.3; api POST /mouse -d "{\"action\":\"down\",\"x\":$1,\"y\":$2}" >/dev/null; sleep 0.3; api POST /mouse -d "{\"action\":\"up\",\"x\":$1,\"y\":$2}" >/dev/null; sleep 0.3; }
gui_seed_profile
gui_start || echo "app not ready"
sleep 6
api POST /mouse -d '{"action":"move","x":800,"y":500}' >/dev/null
api POST /key -d '{"action":"down","key":"T"}' >/dev/null; api POST /key -d '{"action":"up","key":"T"}' >/dev/null
sleep 6
nodes > "$OUT/tree-text-tool.txt"; shot 1-text-tool
read X Y < <(grep -m1 "InputTextField" "$OUT/tree-text-tool.txt" | awk '{print $2, $3}')
[ -n "$X" ] && click $X $Y && sleep 1
api POST /key -d '{"action":"down","key":"End"}' >/dev/null; api POST /key -d '{"action":"up","key":"End"}' >/dev/null
api POST /text -d '{"text":" edited"}' >/dev/null
sleep 6
nodes > "$OUT/tree-edited.txt"; shot 3-edited
grep "| Font \|InputText\|edited" "$OUT/tree-edited.txt" >> "$OUT/result.txt"
gui_stop
