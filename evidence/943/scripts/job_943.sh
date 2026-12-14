#!/bin/bash
# #943 confirmation job: the print-volume check of 3.0 and 2.9.7 on the MK3S bed (250 x 210 mm,
# 210 mm high), with 2.9.7 on the real MK3S printer profile this time.
# Run from the workdir root (the 3.0 tree), with the named caches /build (3.0), /build297 and
# /deps297 (2.9.7, built by job_297.sh). Never rebuilds 2.9.7: exits 3 if its binary is missing.
# Every slice is bounded (timeout + address-space cap) and recorded in runs.jsonl.
set -u
JOBS=${JOBS:-8}
O=e33/out943; mkdir -p "$O/30" "$O/297"
P297=$(ls /build297/src/prusa-slicer 2>/dev/null || ls /build297/src/PrusaSlicer 2>/dev/null)
if [ -z "$P297" ] || [ ! -x "$P297" ]; then
  echo "NO_297_CACHE"; { ls -la /build297 /build297/src; ls -la /deps297; } > "$O/cache_check.txt" 2>&1; exit 3
fi
B=/build; L=$B/src/slic3r-app-launcher/slic3r-app-launcher
grep -E '^CMAKE_BUILD_TYPE' $B/CMakeCache.txt > "$O/build_type.txt" 2>&1
cmake --build $B --target slic3r-app-launcher -j"$JOBS" > "$O/build30.log" 2>&1 || { echo "3.0 build failed"; tail -30 "$O/build30.log"; exit 1; }
sha256sum "$L" "$P297" | sed 's|  .*/|  |' > "$O/binaries.sha256"
HOME=$PWD/$O/home; mkdir -p "$HOME"; export HOME
cd e33
OO=out943

HSW="--layer-height 0.3 --first-layer-height 0.2 --perimeters 2 --fill-density 15% --fill-pattern rectilinear --extrusion-width 0.9 --perimeter-extrusion-width 0.9 --external-perimeter-extrusion-width 0.9 --solid-infill-extrusion-width 0.9 --infill-extrusion-width 0.9 --top-solid-layers 4 --bottom-solid-layers 3 --top-solid-min-thickness 1.2 --bottom-solid-min-thickness 0.8"
COMMON=(--arc-fitting disabled --skirts 0 --brim-width 0 --no-binary-gcode)

# 3.0 profiles (as scripts/run30.sh); N08 = the same printer with a 0.8 mm nozzle
MK3S30=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
"$L" "${MK3S30[@]}" --save $OO/30/cfg_mk3s.json > $OO/30/cfg_save.log 2>&1
python3 -B -c 'import json,sys; d=json.load(open(sys.argv[1])); t=d["preset"]["hw_config"]["tools"]; t[next(iter(t))]["features"]["nozzle_diameter"]=0.8; json.dump(d,open(sys.argv[2],"w"))' $OO/30/cfg_mk3s.json $OO/30/cfg_n08.json

# 2.9.7 datadir, fixed: the vendor section installs the printer model with the "model:" prefix
# (without it no model is installed and the CLI silently falls back to "- default FFF -").
DD=$PWD/datadir943; mkdir -p "$DD/vendor"; cp ini297/PrusaResearch.ini "$DD/vendor/PrusaResearch.ini"
printf '[vendor:PrusaResearch]\nmodel:MK3S = 0.4\n\n[filaments]\nGeneric PLA = 1\n' > "$DD/PrusaSlicer.ini"
MK3S297=(--datadir "$DD" --printer-profile "Original Prusa i3 MK3S & MK3S+" --print-profile "0.20mm QUALITY @MK3" --material-profile "Generic PLA")
"$P297" "${MK3S297[@]}" --save $OO/297/cfg_mk3s.ini > $OO/297/cfg_save.log 2>&1
grep -E '^(printer_settings_id|filament_settings_id|print_settings_id|bed_shape|max_print_height) =' $OO/297/cfg_mk3s.ini > $OO/297/cfg_check.txt
cat $OO/297/cfg_check.txt
OK297=1; grep -q '^printer_settings_id = Original Prusa i3 MK3S & MK3S+$' $OO/297/cfg_check.txt || OK297=0
echo "2.9.7 profile loaded: $OK297" | tee $OO/297/profile_ok.txt

# name | model | set | extra options (HSW expands) ; placement: STL -> --center 125,105, 3MF edge -> --dont-arrange
CASES="e943_x249.9|models943/e943_x249.9.stl|MK3S|
e943_x250.1|models943/e943_x250.1.stl|MK3S|
e943_y209.9|models943/e943_y209.9.stl|MK3S|
e943_y210.1|models943/e943_y210.1.stl|MK3S|
e943_z209.9|models943/e943_z209.9.stl|MK3S|
e943_z210.1|models943/e943_z210.1.stl|MK3S|
e943_edge_in|models943/e943_edge_in.3mf|MK3S|EDGE
e943_edge_out|models943/e943_edge_out.3mf|MK3S|EDGE
i284_bin_6|models/i284_bin_6.stl|MK3S|
i285_tray_rot45|models/i285_tray_rot45.3mf|MK3S|
i280_hsw_rot30|models/i280_hsw_rot30.stl|N08|HSW"

slice() {  # version name model set extra
  local v=$1 n=$2 m=$3 set=$4 extra=$5 o place prof
  o=$OO/$v/$n.gcode
  place=(--center 125,105); [ "$extra" = EDGE ] && { place=(--dont-arrange); extra=""; }
  extra="${extra/HSW/$HSW}"
  if [ "$v" = 30 ]; then
    if [ "$set" = N08 ]; then prof=(--load $OO/30/cfg_n08.json); else prof=("${MK3S30[@]}"); fi
    # shellcheck disable=SC2086
    python3 -B scripts/bounded.py "$n" 300 24 "$o.log" -- "$L" "${prof[@]}" "${COMMON[@]}" $extra "${place[@]}" -g -o "$o" "$m" >> $OO/$v/runs.jsonl
  else
    prof=("${MK3S297[@]}"); [ "$set" = N08 ] && prof+=(--nozzle-diameter 0.8)
    # shellcheck disable=SC2086
    python3 -B scripts/bounded.py "$n" 300 24 "$o.log" -- "$P297" "${prof[@]}" "${COMMON[@]}" $extra "${place[@]}" --export-gcode -o "$o" "$m" >> $OO/$v/runs.jsonl
  fi
  if [ -f "$o" ]; then
    python3 -B scripts/gext943.py "$n" "$o" >> $OO/$v/extents.jsonl
    rm -f "$o"
  else
    printf '{"label": "%s", "no_gcode": true, "log_tail": %s}\n' "$n" "$(tail -3 "$o.log" | python3 -B -c 'import sys,json; print(json.dumps(sys.stdin.read()[-400:]))')" >> $OO/$v/extents.jsonl
  fi
}

while IFS='|' read -r n m set extra; do slice 30 "$n" "$m" "$set" "$extra"; done <<< "$CASES"
if [ "$OK297" = 1 ]; then
  while IFS='|' read -r n m set extra; do slice 297 "$n" "$m" "$set" "$extra"; done <<< "$CASES"
else
  echo "2.9.7 MK3S profile did not load: 2.9.7 cases skipped"
fi

# (The job then reran a reporter file privately; that part is not published.)
echo "==> job_943 done"
