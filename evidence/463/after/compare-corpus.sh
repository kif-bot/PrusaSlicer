#!/usr/bin/env bash
# Compares the corpus exported by the base build with the corpus exported by the head build.
# Both builds run fff_print_tests "Line context markers do not change the exported G-code", which
# writes "<job>_with_markers.gcode" without the lines containing the export time to the directory
# in LINE_CONTEXT_TEST_DUMP_DIR. The head build also runs "An identity post-processor keeps the
# G-code and its line contexts", which writes "<job>_identity_hook.gcode": the same job exported
# through the post-processing chain with a hook returning the body unchanged.
#
# Masked: the per-process random config_id UUID, and the lines of the two new config keys
# print_post_processors and printer_post_processors (JSON and INI config blocks), which are
# listed separately.
#
# Usage: compare-corpus.sh BASE_DUMP_DIR HEAD_DUMP_DIR
set -euo pipefail
base=$1
head=$2
keys='^;( +"print(er)?_post_processors": \[\],| print(er)?_post_processors = )$'
mask() { sed -E 's/("config_id": ")[^"]*"/\1<uuid>"/' "$1" | grep -Ev "$keys"; }
for kind in with_markers identity_hook; do
    echo "== base <job>_with_markers.gcode vs head <job>_${kind}.gcode"
    for f in "$base"/*_with_markers.gcode; do
        n=$(basename "$f" _with_markers.gcode)
        h="$head/${n}_${kind}.gcode"
        a=$(mask "$f" | sha256sum | cut -d' ' -f1)
        b=$(mask "$h" | sha256sum | cut -d' ' -f1)
        d=$(diff <(mask "$f") <(mask "$h") | grep -c '^[<>]' || true)
        echo "$n: $(wc -l < "$f") / $(wc -l < "$h") lines, base sha256 $a, head sha256 $b, differing lines $d"
    done
done
echo "== the masked lines of the new keys in each head file (expected: 4 per file, none in base)"
for f in "$head"/*.gcode; do
    echo "$(basename "$f"): $(grep -Ec "$keys" "$f") head, $(grep -Ec "$keys" "$base/$(basename "$f" | sed 's/_identity_hook/_with_markers/')") base"
done
