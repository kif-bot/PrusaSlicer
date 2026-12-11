#!/bin/bash
# Usage: run.sh <launcher binary>. Slices each project variant and prints the infill figures.
BIN="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
DIR="$(cd "$(dirname "$0")" && pwd)"
WORK=$(mktemp -d); export HOME=$WORK/home; mkdir -p "$HOME"
cd "$WORK"
for p in A-as-is B-tool-50 C-no-object-override D-no-object-override-tool-50; do
    echo "== $p"
    "$BIN" --export-gcode -o "$WORK/$p.gcode" --loglevel 1 "$DIR/$p.3mf" > "$WORK/$p.log" 2>&1
    echo "exit code: $?"
    [ -f "$WORK/$p.gcode" ] || { grep -v '^\[' "$WORK/$p.log" | sed "s|$WORK/||g;s|$DIR/||g" | tail -5; continue; }
    grep -E '^; (fill_density|filament used \[g\]|filament used \[mm\]|total filament used \[g\]) =' "$WORK/$p.gcode"
    python3 -B - "$WORK/$p.gcode" <<'PY'
import re, sys
e = {}; t = None
for line in open(sys.argv[1], errors='replace'):
    if line.startswith(';TYPE:'):
        t = line[6:].strip(); continue
    if line[:3] in ('G1 ', 'G2 ', 'G3 '):
        m = re.search(r' E(-?[\d.]+)', line)
        if m and t:
            v = float(m.group(1))
            if v > 0: e[t] = e.get(t, 0) + v
for k in ('Internal infill', 'Solid infill', 'Perimeter', 'External perimeter'):
    print(f'extruded filament, {k}: {e.get(k, 0):.1f} mm')
PY
done
