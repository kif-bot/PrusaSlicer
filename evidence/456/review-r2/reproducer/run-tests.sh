#!/bin/bash
# Usage: run-tests.sh <test binary> <output dir>
# Runs every reproducer of this round separately, so that an abort does not hide the others.
bin=$1; out=$2; mkdir -p "$out"
tests=(
  "Legacy 3MF with an empty nozzle value has no nozzle value of any tool"
  "HwPrinterConfig json with inconsistent tools is rejected"
  "HwPrinterConfig json with malformed nodes is rejected"
  "A loaded project configuration can be used"
  "A project configuration which cannot be used is rejected"
  "A Connect HW config with a feeder not attached to a tool is not evaluated"
  "HwPrinterConfig json written by any version is loaded"
  "HwPrinterConfig json roundtrip"
  "Loading a project configuration checks its consistency"
)
: > "$out/summary.txt"
i=0
for t in "${tests[@]}"; do
  i=$((i+1))
  "$bin" "$t" > "$out/$i.log" 2>&1
  rc=$?
  case $rc in
    0) st=passed;; 134) st="aborted (SIGABRT)";; 136) st="crashed (SIGFPE)";; 139) st="crashed (SIGSEGV)";; *) st="failed (exit $rc)";;
  esac
  printf '%-80s %s\n' "$t" "$st" | tee -a "$out/summary.txt"
done
