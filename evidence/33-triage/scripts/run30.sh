#!/bin/bash
# Slice every case of cases.txt with the 3.0 CLI, bounded in time and address space.
# Usage: run30.sh <launcher binary>; run from the directory holding models/ and scripts/.
# Writes out30/<case>.gcode, .log, .json (G-code metrics) and out30/runs.jsonl (time, peak RSS).
L="$1"; OUT=out30; mkdir -p $OUT
HSW="--layer-height 0.3 --first-layer-height 0.2 --perimeters 2 --fill-density 15% --fill-pattern rectilinear --extrusion-width 0.9 --perimeter-extrusion-width 0.9 --external-perimeter-extrusion-width 0.9 --solid-infill-extrusion-width 0.9 --infill-extrusion-width 0.9 --top-solid-layers 4 --bottom-solid-layers 3 --top-solid-min-thickness 1.2 --bottom-solid-min-thickness 0.8"
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
if [ ! -f $OUT/cfg_n08.json ]; then
  "$L" "${MK3S[@]}" --save $OUT/cfg_mk3s.json > $OUT/cfg_save.log 2>&1
  python3 -B -c 'import json,sys; d=json.load(open(sys.argv[1])); t=d["preset"]["hw_config"]["tools"]; t[next(iter(t))]["features"]["nozzle_diameter"]=0.8; json.dump(d,open(sys.argv[2],"w"))' $OUT/cfg_mk3s.json $OUT/cfg_n08.json
  "$L" --query-printer-models > $OUT/printer_models.txt 2>&1
fi
MMU_PRINTER="Prusa MK3S & MK3S+ MMU3 0.4"
if [ ! -f $OUT/mmu_profiles.txt ]; then
  "$L" --query-print-tool-filament-profiles --printer-profile "$MMU_PRINTER" > $OUT/mmu_query.json 2>&1
  python3 -B scripts/pick_profiles.py $OUT/mmu_query.json "0.20mm QUALITY" "Generic PLA" > $OUT/mmu_profiles.txt
fi
MMU_PRINT=$(sed -n 1p $OUT/mmu_profiles.txt); MMU_FIL=$(sed -n 2p $OUT/mmu_profiles.txt)
grep -v '^#' "${CASES:-scripts/cases.txt}" | grep -v '^\s*$' | while IFS='|' read -r name model set tmo asgb extra; do
  [ -n "$ONLY" ] && [[ "$name" != $ONLY* ]] && continue
  extra="${extra/HSW/$HSW}"
  o=$OUT/$name.gcode
  case "$set" in
    MK3S) prof=("${MK3S[@]}");;
    N08) prof=(--load $OUT/cfg_n08.json);;
    MMU) prof=();;
  esac
  if [ "$set" = MMU ]; then
    # shellcheck disable=SC2086
    python3 -B scripts/bounded.py "$name" "$tmo" "$asgb" "$o.log" -- "$L" --printer-profile "$MMU_PRINTER" --print-profile "$MMU_PRINT" --material-profile "$MMU_FIL" --arc-fitting disabled --skirts 0 $extra --no-binary-gcode -g -o "$o" "models/$model" >> $OUT/runs.jsonl
  else
    # shellcheck disable=SC2086
    python3 -B scripts/bounded.py "$name" "$tmo" "$asgb" "$o.log" -- "$L" "${prof[@]}" --arc-fitting disabled --skirts 0 $extra --center 125,105 --no-binary-gcode -g -o "$o" "models/$model" >> $OUT/runs.jsonl
  fi
  [ -f "$o" ] && { ls -l "$o" | awk -v n="$name" '{print "{\"label\": \"" n "\", \"gcode_bytes\": " $5 "}"}' >> $OUT/sizes.jsonl; python3 -B scripts/gcode_layers.py "$o" > $OUT/$name.json; }
  # big G-code is not kept; the metrics are
  case "$name" in i279_*|i284_*) rm -f "$o";; esac
done
echo "==> run30 done"
