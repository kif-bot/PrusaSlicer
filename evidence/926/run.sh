#!/bin/bash
# #926 after merging master: incremental build, full ctest, and the TIMEOUT of every ctest test.
# Usage: run.sh MODE [rerun]
set -u
MODE=${1:-mr}; E=evidence-926mr; B=build; R=$E/$MODE; mkdir -p $R
if [ "${2:-}" != rerun ]; then
  cmake -S . -B $B > $R/configure.log 2>&1; echo "configure-exit $?"
  cmake --build $B -j8 > $R/build.log 2>&1; rc=$?; echo "build-exit $rc"
  if [ $rc -ne 0 ]; then grep -m20 -B2 -A8 "error" $R/build.log; exit 1; fi
  ctest --test-dir $B --show-only=json-v1 > $R/show-only.json 2> $R/show-only.err; echo "show-only-exit $?"
  python3 -B - $R/show-only.json > $R/timeouts.txt <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
n = 0
for t in d["tests"]:
    to = next((p["value"] for p in t.get("properties", []) if p["name"] == "TIMEOUT"), None)
    n += to is not None
    print(f'{t["name"]:40s} {to}')
print(f'{n} of {len(d["tests"])} tests have a TIMEOUT')
PY
  tail -1 $R/timeouts.txt
  ctest --test-dir $B -j4 --output-on-failure > $R/ctest.txt 2>&1; echo "ctest-exit $?"; tail -15 $R/ctest.txt
else
  ctest --test-dir $B -j4 --rerun-failed --output-on-failure > $R/ctest-rerun.txt 2>&1; echo "ctest-rerun-exit $?"; tail -15 $R/ctest-rerun.txt
fi
echo "==> JOB DONE"
