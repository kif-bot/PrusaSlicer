#!/bin/bash
# job.sh <build> <out> <before|after>: the File > Export menu; after: Export Config..., its error,
# Ctrl+E, and the exported file compared with --save of the command line.
set -x
E=$(cd "$(dirname "$0")" && pwd)
BUILD=$(cd "$1" && pwd); OUT=$2; MODE=$3
D=/tmp/s5a-export; rm -rf $D; mkdir -p $D
rm -rf "$OUT"; mkdir -p "$OUT"
"$E/run.sh" "$BUILD" "$OUT/gui" export.py "$MODE" $D; r=$?
"$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" --help > "$OUT/help.txt" 2>&1
if [ "$MODE" = after ]; then
    CLI="$BUILD/src/slic3r-app-launcher/slic3r-app-launcher"
    cp $D/exported.json $D/exported-ctrl-e.json "$OUT/" 2>/dev/null
    # --save of the same printer, print and material profiles as the exported file selects.
    eval "$(python3 - $D/exported.json <<'PY'
import json, shlex, sys
p = json.load(open(sys.argv[1]))["preset"]
print("PRINTER=" + shlex.quote(p["hw_config"]["config_name"]))
print("PRINT=" + shlex.quote(p["print"]["name"]))
print("MATERIAL=" + shlex.quote(p["materials"][0]["name"]))
PY
)"
    (cd $D && "$CLI" --printer-profile "$PRINTER" --print-profile "$PRINT" --material-profile "$MATERIAL" --save cli-save.json) > "$OUT/cli-save.log" 2>&1; echo "cli-save exit=$?" >> "$OUT/cli-save.log"
    (cd $D && "$CLI" --load exported.json --save cli-load-save.json) > "$OUT/cli-load-save.log" 2>&1; echo "cli-load-save exit=$?" >> "$OUT/cli-load-save.log"
    cp $D/cli-save.json $D/cli-load-save.json "$OUT/" 2>/dev/null
    { echo "== Export Config vs --save of the same profiles"; python3 "$E/compare.py" $D/exported.json $D/cli-save.json
      echo "== Export Config vs --load of it and --save"; python3 "$E/compare.py" $D/exported.json $D/cli-load-save.json
      echo "== Export Config vs Ctrl+E"; python3 "$E/compare.py" $D/exported.json $D/exported-ctrl-e.json; } > "$OUT/diff.txt" 2>&1
    cat "$OUT/diff.txt"
fi
echo "r=$r"
[ $r = 0 ]
