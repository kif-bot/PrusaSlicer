#!/bin/bash
# job.sh <before|after>: G-code of the #195 project and the GUI scenario.
E=$(cd "$(dirname "$0")" && pwd); MODE=$1; BUILD=$PWD/${BUILD:-build}
rm -rf "$E/out-$MODE"; mkdir -p "$E/out-$MODE"
"$E/gcode.sh" "$BUILD" "$E/out-$MODE/gcode"
python3 "$E/tools.py" "$E"/out-$MODE/gcode/*.gcode > "$E/out-$MODE/tools.txt"; cat "$E/out-$MODE/tools.txt"
"$E/run.sh" "$BUILD" "$E/out-$MODE/gui" scene.py "$E/in/i195-wipe.3mf"; echo "gui rc=$?"
echo '==> Job done.'
