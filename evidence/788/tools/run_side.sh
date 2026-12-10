#!/bin/bash
# Runs the #788 before/after measurements for one side, from the root of a build tree of the
# branch (build directory given as $BUILD).
#   run_side.sh <label> <evidence dir>
# The evidence dir holds the corpus (corpus/), the V3 tools (v3tools/) and this tool.
# Outputs go to <evidence dir>/out-<label>/.
set -u
LABEL=$1
EV=$(cd "$2" && pwd)
OUT=$EV/out-$LABEL
mkdir -p "$OUT"
# The meshes: the corpus objects (incl. the #96 trees) and the meshes of the source tree.
if [ ! -e "$EV/meshes.txt" ]; then
  { ls "$EV"/corpus/*/*.stl; ls tests/data/*.obj; find resources tests/data/test_stl tests/data/test_3mf -name '*.stl' | sort; } \
    > "$EV/meshes.txt"
fi
TESTS=$(find "$BUILD" -name slic3r-biz-algorithms-tests -type f | head -1)
# A copy for timing.sh, which runs both sides alternately.
cp "$TESTS" "$EV/tests-$LABEL"
# 1. The unit tests of the fix.
"$TESTS" "[convex_hull]" > "$OUT/unit-tests.txt" 2>&1
echo "exit $?" >> "$OUT/unit-tests.txt"
# 2. Hulls on real meshes.
HULL_MESHES=$EV/meshes.txt "$TESTS" "[.hull_corpus]" > "$OUT/hulls.tsv" 2> "$OUT/hulls-stderr.txt"
# 3. The V3 corpus through the CLI: collision verdicts, strict exit codes, arrange.
if [ -n "${SKIP_CLI:-}" ]; then
  echo "==> Done."
  exit 0
fi
DATADIR=$(mktemp -d)
export P30="$BUILD/src/slic3r-app-launcher/slic3r-app-launcher --datadir $DATADIR"
"$EV/v3tools/run30.sh" "$EV/corpus" "$OUT/cli" > "$OUT/cli-run.txt" 2>&1
rm -rf "$DATADIR"
echo "==> Done."
