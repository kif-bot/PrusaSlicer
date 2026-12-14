#!/bin/bash
# Slice the #278 corpus subset (scripts/cases278.txt) serially with one launcher, each run bounded in
# time and address space. Usage: corpus278.sh <launcher> <out dir>; run from e33/.
# Writes <out>/<case>.gcode, .log, .profile (which configuration sliced) and <out>/runs.jsonl.
# ONLY="name1 name2" slices only these cases. OWN projects fall back to the -pm copy, then to the MK3S
# profiles with the project's geometry. --center 125,105 unless the case gives its own centre.
L="$1"; OUT="$2"; mkdir -p "$OUT/home"; export HOME=$PWD/$OUT/home
AS_GB=${AS_GB:-24}
HSW="--layer-height 0.3 --first-layer-height 0.2 --perimeters 2 --fill-density 15% --fill-pattern rectilinear --extrusion-width 0.9 --perimeter-extrusion-width 0.9 --external-perimeter-extrusion-width 0.9 --solid-infill-extrusion-width 0.9 --infill-extrusion-width 0.9 --top-solid-layers 4 --bottom-solid-layers 3 --top-solid-min-thickness 1.2 --bottom-solid-min-thickness 0.8"
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
COMMON=(--arc-fitting disabled --no-binary-gcode)
"$L" "${MK3S[@]}" --save "$OUT/cfg_mk3s.json" > "$OUT/cfg_save.log" 2>&1
python3 -B -c 'import json,sys; d=json.load(open(sys.argv[1])); t=d["preset"]["hw_config"]["tools"]; t[next(iter(t))]["features"]["nozzle_diameter"]=0.8; json.dump(d,open(sys.argv[2],"w"))' "$OUT/cfg_mk3s.json" "$OUT/cfg_n08.json"
grep -v '^#' scripts/cases278.txt | grep -v '^\s*$' | while IFS='|' read -r name model set tmo extra; do
  [ -n "${ONLY:-}" ] && [[ " $ONLY " != *" $name "* ]] && continue
  C=(--center 125,105); [[ "$extra" == *--center* ]] && C=()
  extra="${extra/HSW/$HSW}"; o=$OUT/$name.gcode; rm -f "$o"
  run() { # run <model> [profile options...]; the model goes last
    local m=$1; shift # shellcheck disable=SC2086
    python3 -B scripts/bounded.py "$name" "$tmo" "$AS_GB" "$o.log" -- "$L" "$@" "${COMMON[@]}" $extra -g -o "$o" "$m" >> "$OUT/runs.jsonl" < /dev/null; }
  case "$set" in
    OWN) run "$model"; p=own
         if [ ! -s "$o" ]; then mv "$o.log" "$o.own.log"; run "${model%.3mf}-pm.3mf"; p=pm; fi
         if [ ! -s "$o" ]; then mv "$o.log" "$o.pm.log"; run "$model" "${MK3S[@]}" "${C[@]}"; p=mk3s-geometry; fi;;
    MK3S) run "$model" "${MK3S[@]}" "${C[@]}"; p=mk3s;;
    N08) run "$model" --load "$OUT/cfg_n08.json" "${C[@]}"; p=mk3s-n08;;
  esac
  [ -s "$o" ] || p="$p FAILED"
  echo "$p" > "$OUT/$name.profile"; echo "$name: $p"
done
echo "==> corpus278 done"
