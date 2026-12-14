#!/usr/bin/env bash
# CLI and GUI evidence for #920; run from the workdir root inside the build environment after a full build; evidence-920/preset-bad.yaml is cli/print-920 bad values.yaml.
set -u
L=build/src/slic3r-app-launcher/slic3r-app-launcher
O=evidence-920/out/ev
rm -rf "$O" .ev-clean .ev-bad .gui-clean .gui-bad; mkdir -p "$O" .ev-clean .ev-bad
python3 -B - <<'PY'
s = 20.0
v = [(x, y, z) for x in (0, s) for y in (0, s) for z in (0, s)]
f = [(0,2,3),(0,3,1),(4,5,7),(4,7,6),(0,1,5),(0,5,4),(2,6,7),(2,7,3),(0,4,6),(0,6,2),(1,3,7),(1,7,5)]
with open("evidence-920/out/ev/cube.stl", "w") as o:
    o.write("solid cube\n")
    for a, b, c in f:
        o.write(" facet normal 0 0 0\n  outer loop\n")
        for i in (a, b, c):
            o.write("   vertex %g %g %g\n" % v[i])
        o.write("  endloop\n endfacet\n")
    o.write("endsolid cube\n")
PY
U=presets/user/prusa-research-fff/PrusaResearch
mkdir -p ".ev-bad/$U"; cp evidence-920/preset-bad.yaml ".ev-bad/$U/print-920 bad values.yaml"
P="Prusa CORE One & One+ 0.4 HF"
# Profiles offered for the printer (clean data dir), and the CLI help of the options used.
$L --datadir .ev-clean --query-printer-models --output "$O/printer-models.json" > "$O/query-models.out" 2>&1; echo "query models exit $?" >> "$O/query-models.out"
$L --datadir .ev-clean --query-print-tool-filament-profiles --printer-profile "$P" --output "$O/profiles-clean.json" > "$O/query-clean.out" 2>&1; echo "query clean exit $?" >> "$O/query-clean.out"
# Clean start: shipped print preset, nothing reported.
$L --datadir .ev-clean -g --printer-profile "$P" --print-profile "0.20mm SPEED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4" -o "$O/clean.gcode" "$O/cube.stl" > "$O/cli-clean.stdout" 2> "$O/cli-clean.stderr"; echo "exit $?" > "$O/cli-clean.exit"
# The user preset with the bad values.
$L --datadir .ev-bad --query-print-tool-filament-profiles --printer-profile "$P" --output "$O/profiles-bad.json" > "$O/query-bad.out" 2>&1; echo "query bad exit $?" >> "$O/query-bad.out"
$L --datadir .ev-bad -g --printer-profile "$P" --print-profile "920 bad values" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4" -o "$O/bad.gcode" "$O/cube.stl" > "$O/cli-bad.stdout" 2> "$O/cli-bad.stderr"; echo "exit $?" > "$O/cli-bad.exit"
for g in clean bad; do grep -E "^; (solid_infill_every_layers|thin_walls|arc_fitting) =" "$O/$g.gcode" > "$O/$g-gcode-values.txt" 2>&1; done
# GUI.
python3 -B evidence-920/gui.py clean > "$O/gui-clean.log" 2>&1; echo "gui clean exit $?" >> "$O/gui-clean.log"
python3 -B evidence-920/gui.py bad > "$O/gui-bad.log" 2>&1; echo "gui bad exit $?" >> "$O/gui-bad.log"
rm -f "$O"/*.gcode.tmp
echo "ev done"
