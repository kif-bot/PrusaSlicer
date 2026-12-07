#!/usr/bin/env bash
# Opens the text tool (key T creates a text object) on an empty bed and records what happens.
# Usage: text-tool.sh <out dir> <fonts: system|none>
BUILD=build-prusaslicer3-u26; OUT=$1; FONTS=$2
. evidence-9/gui.sh
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
if [ "$FONTS" = none ]; then
    # No installed font at all: the text tool has to use the font shipped with the application.
    mkdir -p "$OUT/no-fonts"
    cat > "$OUT/fonts.conf" <<CONF
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig>
  <dir>$OUT/no-fonts</dir>
  <cachedir>$OUT/fc-cache</cachedir>
</fontconfig>
CONF
    export FONTCONFIG_FILE=$OUT/fonts.conf
fi
gui_seed_profile
gui_start || echo "app not ready"
find_text() { api GET /tree | python3 -c "
import json,sys
t=json.load(sys.stdin)
def walk(n):
    if n.get('props',{}).get('text')==sys.argv[1] and n.get('rect'):
        r=n['rect']; print(r[0]+r[2]/2, r[1]+r[3]/2); sys.exit()
    for c in n.get('children',[]): walk(c)
for r in t['roots']: walk(r)" "$1"; }
click() { api POST /mouse -d "{\"action\":\"move\",\"x\":$1,\"y\":$2}" >/dev/null; api POST /mouse -d "{\"action\":\"down\",\"x\":$1,\"y\":$2}" >/dev/null; api POST /mouse -d "{\"action\":\"up\",\"x\":$1,\"y\":$2}" >/dev/null; }
# Click through the welcome wizard of a fresh profile.
for step in $(seq 1 8); do
    clicked=""
    for label in "Get started" "Continue" "Finish" "Done" "Skip" "Close"; do
        read X Y < <(find_text "$label")
        if [ -n "$X" ]; then click $X $Y; clicked=1; sleep 1; break; fi
    done
    [ -z "$clicked" ] && break
done
shot after-welcome
api POST /mouse -d '{"action":"move","x":750,"y":500}' >/dev/null
api POST /key -d '{"action":"down","key":"T"}' >/dev/null
api POST /key -d '{"action":"up","key":"T"}' >/dev/null
sleep 5
if gui_alive && api GET /status >/dev/null; then
    echo "application running after the text tool opened" | tee "$OUT/result.txt"
    api GET /tree | python3 -c "
import json,sys
t=json.load(sys.stdin); out=[]
def walk(n):
    s=n.get('props',{}).get('text')
    if s: out.append(s)
    for c in n.get('children',[]): walk(c)
for r in t['roots']: walk(r)
print('\n'.join(out))" > "$OUT/texts.txt"
else
    echo "application not running after the text tool opened" | tee "$OUT/result.txt"
fi
shot text-tool
gui_stop
grep -i -E "abort|assert|segmentation|terminate" "$OUT/app.log" | head -5 | sed 's|/[^ ]*/||g' > "$OUT/app-errors.txt"
