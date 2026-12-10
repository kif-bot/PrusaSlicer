#!/usr/bin/env bash
# Runs every test case of a Catch2 binary in its own process, so an abort does not hide the rest.
# Usage: each-case.sh <test binary> <output dir> [jobs]
BIN=$(readlink -f "$1"); OUT=$2; JOBS=${3:-12}
mkdir -p "$OUT"; OUT=$(readlink -f "$OUT")
"$BIN" --list-tests --verbosity quiet > "$OUT/names.txt"
run() { n=$(printf '%s' "$1" | md5sum | cut -c1-8); name=${1//,/\\,}; name=${name//[/\\[}
        if "$BIN" "$name" > "$OUT/$n.log" 2>&1; then echo "PASS $1"; else echo "FAIL $1 ($n.log)"; fi; }
export -f run; export BIN OUT
tr '\n' '\0' < "$OUT/names.txt" | xargs -0 -P "$JOBS" -I{} bash -c 'run "$@"' _ {} > "$OUT/results.txt"
grep -c ^PASS "$OUT/results.txt"; grep ^FAIL "$OUT/results.txt"
