#!/bin/bash
# Usage: run-tests.sh <test binary> <output dir>
# Runs every reproducer of this round separately, so that an abort does not hide the others.
bin=$1; out=$2; mkdir -p "$out"
tests=(
  "Preset Evaluator keeps the default of an empty extruder offset of a profile"
  "Preset Evaluator offers no print of a bundle without some kind of presets"
  "Loading an empty extruder offset reports an issue"
  "Loaded extruder offset has a value per tool"
  "Legacy empty per filament override is not used"
  "Legacy extruder offset has a value per extruder"
  "Legacy empty nozzle diameter describes one extruder"
  "3MF with malformed volume or layer range settings is loaded with an issue"
  "Loading a project configuration checks its consistency"
  "HwPrinterConfig json with inconsistent tools is rejected"
  "HwPrinterConfig json with addresses counted from 1 is loaded"
  "Print and tool print presets can be saved with a custom layer height"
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
