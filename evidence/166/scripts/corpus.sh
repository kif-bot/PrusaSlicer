#!/bin/bash
# usage: corpus.sh <launcher> <out-dir> [name...]: slice corpus/m/<name>.3mf to text G-code,
# record wall time and peak RSS of each slice in <out-dir>/stats.txt
cd "$(dirname "$0")"
L=$1; O=$2; shift 2
mkdir -p "$O"
NAMES=("$@"); [ ${#NAMES[@]} -eq 0 ] && NAMES=($(cd m && ls *.3mf | sed 's/\.3mf$//'))
for n in "${NAMES[@]}"; do
  H=$(mktemp -d); export HOME=$H
  python3 timed.py "$O/$n.time" timeout 1800 "$L" --export-gcode "m/$n.3mf" --binary-gcode=0 --output "$O/$n.gcode" > "$O/$n.log" 2>&1
  rc=$?
  echo "$n rc=$rc $(cat $O/$n.time | tail -1)" | tee -a "$O/stats.txt"
  rm -rf "$H"
done
