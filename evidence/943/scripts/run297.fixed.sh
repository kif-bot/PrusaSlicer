#!/bin/bash
# Same cases with PrusaSlicer 2.9.7 (public tag) and its bundled Prusa profiles.
# Usage: run297.sh <prusa-slicer binary> <2.9.7 resources/profiles/PrusaResearch.ini>
P="$1"; INI="$2"; OUT=out297; DD=$PWD/datadir297; mkdir -p "$DD/vendor" $OUT
cp "$INI" "$DD/vendor/PrusaResearch.ini"
# The vendor section installs printer models with the "model:" prefix. Without it no model is
# installed, the printer and filament presets stay invisible, and 2.9.7 silently falls back to
# "- default FFF -" (200 x 200 mm bed, 200 mm high) and the default filament (#943).
printf '[vendor:PrusaResearch]\nmodel:MK3S = 0.4\nmodel:MK3SMMU3 = 0.4\nmodel:XL5IS = 0.4\n\n[filaments]\nGeneric PLA = 1\n' > "$DD/PrusaSlicer.ini"
HSW="--layer-height 0.3 --first-layer-height 0.2 --perimeters 2 --fill-density 15% --fill-pattern rectilinear --extrusion-width 0.9 --perimeter-extrusion-width 0.9 --external-perimeter-extrusion-width 0.9 --solid-infill-extrusion-width 0.9 --infill-extrusion-width 0.9 --top-solid-layers 4 --bottom-solid-layers 3 --top-solid-min-thickness 1.2 --bottom-solid-min-thickness 0.8"
MK3S=(--datadir "$DD" --printer-profile "Original Prusa i3 MK3S & MK3S+" --print-profile "0.20mm QUALITY @MK3" --material-profile "Generic PLA")
# Stop if the MK3S printer profile does not load (the header must name it, not the default).
"$P" "${MK3S[@]}" --save $OUT/cfg_mk3s.ini > $OUT/cfg_save.log 2>&1
grep -q '^printer_settings_id = Original Prusa i3 MK3S & MK3S+$' $OUT/cfg_mk3s.ini || { echo "2.9.7 MK3S profile did not load"; exit 2; }
mapfile -t MMU_PRINTERS < <(grep -o '^\[printer:Original Prusa i3 MK3S & MK3S+ MMU3[^]]*\]' "$INI" | sed 's/^\[printer://; s/\]$//')
grep -v '^#' "${CASES:-scripts/cases.txt}" | grep -v '^\s*$' | while IFS='|' read -r name model set tmo asgb extra; do
  [ -n "$ONLY" ] && [[ "$name" != $ONLY* ]] && continue
  extra="${extra/HSW/$HSW}"
  o=$OUT/$name.gcode
  case "$set" in
    MK3S) prof=("${MK3S[@]}");;
    N08) prof=("${MK3S[@]}" --nozzle-diameter 0.8);;
    MMU) p="${MMU_PRINTERS[0]}"; prof=(--datadir "$DD" --printer-profile "$p" --print-profile "0.20mm QUALITY @MK3" --material-profile "Generic PLA");;
  esac
  ctr="--center 125,105"; [[ "$extra" == *--center* ]] && ctr=""
  # shellcheck disable=SC2086
  python3 -B scripts/bounded.py "$name" "$tmo" "$asgb" "$o.log" -- "$P" "${prof[@]}" --arc-fitting disabled --skirts 0 $extra $ctr --no-binary-gcode --export-gcode -o "$o" "models/$model" >> $OUT/runs.jsonl
  [ -f "$o" ] && { ls -l "$o" | awk -v n="$name" '{print "{\"label\": \"" n "\", \"gcode_bytes\": " $5 "}"}' >> $OUT/sizes.jsonl; python3 -B scripts/gcode_layers.py "$o" > $OUT/$name.json; }
  case "$name" in i279_*|i284_*) rm -f "$o";; esac
done
echo "==> run297 done"
