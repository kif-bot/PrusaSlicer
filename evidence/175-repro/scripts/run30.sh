#!/bin/bash
# Slice every case of cases.txt with the 3.0 CLI, once with Arachne and once with Classic.
# Arc fitting is disabled (counts and geometry are measured on G1 moves); --arc-default
# as 2nd argument keeps the profile's arc fitting instead (realistic output).
# Usage: run30.sh <launcher binary> [--arc-default] ; run from the directory holding models/ and scripts/
L="$1"; ARC="--arc-fitting disabled"; SUF=""
[ "$2" = "--arc-default" ] && { ARC=""; SUF="_arcdef"; }
OUT="${OUT:-out30}"; mkdir -p "$OUT"
grep -v "^#" "${CASES:-scripts/cases.txt}" | grep -v '^\s*$' | while IFS='|' read -r name model print fil extra; do
  printer="Prusa MK3S & MK3S+ 0.4"
  case "$print" in *MINI*) printer="Prusa MINI & MINI+ 0.4";; esac
  case "$fil" in *@XL*) printer="Prusa XL 5T 0.4, 0.4, 0.4, 0.4, 0.4";; esac  # XL materials: the 5-tool XL
  prof=(--printer-profile "$printer" --print-profile "$print" --material-profile "$fil")
  case "$extra" in N08*)
    # 0.8 mm nozzle: the 3.0 CLI has no nozzle option, so load the MK3S preset with the nozzle changed
    if [ ! -f cfg_mk3s_n08.json ]; then
      $L "${prof[@]}" --save cfg_mk3s.json > /dev/null 2>&1
      python3 -B -c 'import json; d=json.load(open("cfg_mk3s.json")); t=d["preset"]["hw_config"]["tools"]; t[next(iter(t))]["features"]["nozzle_diameter"]=0.8; json.dump(d,open("cfg_mk3s_n08.json","w"))'
    fi
    prof=(--load cfg_mk3s_n08.json); extra="${extra#N08}";;
  esac
  [ -n "$ONLY" ] && [[ "$name" != $ONLY* ]] && continue
  for gen in ${GENS:-arachne classic}; do
    o=$OUT/${name}_${gen}${SUF}.gcode
    # shellcheck disable=SC2086
    $L "${prof[@]}" \
       --perimeter-generator $gen $ARC --skirts 0 $extra --center 125,105 --no-binary-gcode \
       -g -o "$o" "models/$model.stl" > "$o.log" 2>&1 || echo "FAILED $o"
  done
done
echo "==> run30 done"
