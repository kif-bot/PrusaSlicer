#!/bin/bash
# #965 reruns on the head build, no build step:
# 1. the two ctest suites that hit the 1800 s ctest timeout in job_head.sh on a heavily loaded machine,
#    with a 5400 s timeout;
# 2. the issue cases on the head and on 2.9.7 with the fixed scripts (the first runs recorded every
#    exit code as 0, and the 2.9.7 MK4S filament profile was not compatible with the printer).
set -u
B=/build; O=e965/out
HOME=$PWD/$O/home; export HOME
while read -r f; do cmp -s "e965/head/$f" "$f" || { echo "not the head version: $f"; exit 1; }; done < e965/files.txt
(cd $B && ninja -n 2>/dev/null | head -3) > "$O/head/ninja_dry_run.txt"
(cd $B && SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 timeout 12000 ctest -j2 --timeout 5400 --output-on-failure -R '^(slic3r-app-cli-tests|slic3r-shared-tests)$') > "$O/head/ctest_rerun.log" 2>&1
echo "ctest exit $?" >> "$O/head/ctest_rerun.log"
(cd e965 && bash repro30.sh $B/src/slic3r-app-launcher/slic3r-app-launcher out/head/repro2) > "$O/head/repro2.log" 2>&1
(cd e965 && bash repro297.sh "$PWD/bin297/src/prusa-slicer" PrusaResearch297.ini out/297b) > "$O/297b.log" 2>&1
echo "==> job_rerun done"
