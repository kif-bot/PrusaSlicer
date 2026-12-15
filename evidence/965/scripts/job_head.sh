#!/bin/bash
# #965 head and 2.9.7 stages, rerun after the first job (job.sh) was killed by the node's
# out-of-memory daemon during the head build; its base stage had finished. The head files are
# already in place (job.sh put them), the build continues incrementally in the same build tree.
set -u
JOBS=${JOBS:-8}
B=/build; O=e965/out
HOME=$PWD/$O/home; export HOME
run_tests() {  # <state> <test binary> <list>
  local T; T=$(find $B -name "$2" -type f -perm -u+x | head -1)
  while read -r name; do
    timeout 900 "$T" "$name" --reporter compact > "$O/$1/test.log.tmp" 2>&1
    echo "exit $? | $2 | $name" >> "$O/$1/tests.txt"
    { echo "=== $2 | $name"; cat "$O/$1/test.log.tmp"; } >> "$O/$1/tests.log"
  done < "$3"
  rm -f "$O/$1/test.log.tmp"
}
# The files must still be the head versions; touch them so a sync with older mtimes cannot hide them.
while read -r f; do cmp -s "e965/head/$f" "$f" || { echo "not the head version: $f"; exit 1; }; touch "$f"; done < e965/files.txt
while read -r f; do sha256sum "$f"; done < e965/files.txt | sed 's|  .*/|  |' > "$O/head/files_rerun.sha256"
cmake --build $B -j"$JOBS" > "$O/head/build_rerun.log" 2>&1 || { echo "head build failed"; grep -B2 -A12 -m3 'error' "$O/head/build_rerun.log" | head -80; exit 1; }
rm -f "$O/head/tests.txt" "$O/head/tests.log"
run_tests head slic3r-app-cli-tests e965/cli_tests.txt
run_tests head slic3r-shared-tests e965/shared_tests.txt
(cd $B && SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 timeout 7200 ctest -j4 --timeout 1800 --output-on-failure) > "$O/head/ctest.log" 2>&1
echo "ctest exit $?" >> "$O/head/ctest.log"
(cd e965 && bash repro30.sh $B/src/slic3r-app-launcher/slic3r-app-launcher out/head/repro) > "$O/head/repro.log" 2>&1
echo "==> head done"

mkdir -p e965/bin297/src
cp "$(ls /build297/src/prusa-slicer 2>/dev/null || ls /build297/src/PrusaSlicer)" e965/bin297/src/prusa-slicer
ln -sfn ../res297/resources e965/bin297/resources
(cd e965 && bash repro297.sh "$PWD/bin297/src/prusa-slicer" PrusaResearch297.ini out/297) > "$O/297.log" 2>&1
echo "==> job965 done"
