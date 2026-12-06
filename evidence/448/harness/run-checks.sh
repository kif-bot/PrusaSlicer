#!/bin/bash
# Runs on the host, not in a container (ThreadSanitizer needs to disable ASLR there).
# Runs the reproducer (Release and ThreadSanitizer) and the face neighbor tests. Usage: run-checks.sh OUTDIR [TESTS]
EV=$(cd "$(dirname "$0")" && pwd)
OUT=$1; TESTS=${2:-1}
mkdir -p "$OUT"
export TSAN_OPTIONS="halt_on_error=0 second_deadlock_stack=1 history_size=4 suppressions=$EV/tsan.supp"
"$EV/race-rel" "[.race]" > "$OUT/race-release.txt" 2>&1; echo "release exit $?" >> "$OUT/race-release.txt"
RACE_RUNS=3 "$EV/race-tsan" "[.race]" > "$OUT/race-tsan.txt" 2>&1; echo "tsan exit $?" >> "$OUT/race-tsan.txt"
if [ "$TESTS" = 1 ]; then
  build-tsan/src/slic3r-biz-algorithms/slic3r-biz-algorithms-tests "[face_neighbors]" > "$OUT/tests-tsan.txt" 2>&1; echo "tsan tests exit $?" >> "$OUT/tests-tsan.txt"
  build-rel/src/slic3r-biz-algorithms/slic3r-biz-algorithms-tests "[face_neighbors]" > "$OUT/tests-release.txt" 2>&1; echo "release tests exit $?" >> "$OUT/tests-release.txt"
fi
echo '==> Done.'
