#!/bin/bash
# Runs the hardware configuration mutation test to the end, also when a case aborts the process.
# Usage: run-mutation.sh <slic3r-shared-tests binary> <output directory> <test data directory>
# Each run prints "CASE <n> [<entry> / <printer>] <mutation>" before a case and "RESULT <n> ..."
# after it. A case without a RESULT aborted the process: it is recorded in crashes.txt, and the
# next run skips every case which already ran (HW_CONFIG_MUTATION_DONE lists them by name).
bin=$(realpath "$1")
out=$(realpath -m "$2")
stored_printer=$(realpath -m "$3")/physical_printer/0e1f2a3b-mutation-test-stored-printer.json
mkdir -p "$out"
rm -f "$out"/run-*.log "$out"/runs.txt "$out"/crashes.txt "$out"/done.txt
touch "$out/done.txt"
cd "$(dirname "$bin")" || exit 1
run=0
while :; do
    log="$out/run-$run.log"
    # A run which aborted leaves the stored printer of its case behind.
    rm -f "$stored_printer"
    HW_CONFIG_MUTATION_DONE="$out/done.txt" timeout 7200 "$bin" \
        "Mutated hardware and project configurations are reported or used consistently" \
        > "$log" 2>&1
    code=$?
    echo "run $run exit $code" >> "$out/runs.txt"
    sed -n 's/^CASE [0-9]* //p' "$log" >> "$out/done.txt"
    if grep -q '^TOTAL' "$log"; then
        break
    fi
    last=$(grep '^CASE ' "$log" | tail -1)
    index=$(echo "$last" | cut -d' ' -f2)
    if [ -z "$last" ] || grep -q "^RESULT $index " "$log"; then
        echo "run $run ended without a case to resume after" >> "$out/runs.txt"
        break
    fi
    why=$(sed 's/\x1b\[[0-9;]*m//g' "$log" | grep -m1 -A1 'what():\|Assertion failed\|SIGSEGV\|SIGABRT' | tr '\n' ' ')
    echo "CRASH ${last#CASE } :: exit $code :: $why" >> "$out/crashes.txt"
    run=$((run + 1))
done
echo "DRIVER_DONE runs=$((run + 1))" >> "$out/runs.txt"
