#!/usr/bin/env bash
# Compares the corpus exported by the base build ("<job>_master.gcode", written by the export-only
# harness test_line_context_export.cpp) with the corpus exported by the head build
# ("<job>_with_markers.gcode", written by fff_print_tests "Line context markers do not change the
# exported G-code"). Both tests write to the directory in LINE_CONTEXT_TEST_DUMP_DIR, without the
# lines containing the export time. The config_id UUID, random per process, is masked here.
#
# Usage: compare-corpus.sh BASE_DUMP_DIR HEAD_DUMP_DIR
set -euo pipefail
base=$1
head=$2
mask() { sed -E 's/("config_id": ")[^"]*"/\1<uuid>"/' "$1"; }
echo "Base vs head: exported G-code of the corpus with markers enabled."
echo "Masked lines: the export time (normalized by the tests) and the per-process random config_id UUID."
for f in "$base"/*_master.gcode; do
    n=$(basename "$f" _master.gcode)
    h="$head/${n}_with_markers.gcode"
    a=$(mask "$f" | sha256sum | cut -d' ' -f1)
    b=$(mask "$h" | sha256sum | cut -d' ' -f1)
    d=$(diff <(mask "$f") <(mask "$h") | grep -c '^[<>]' || true)
    echo "$n: $(wc -l < "$f") lines, base sha256 $a, head sha256 $b, differing lines $d"
done
