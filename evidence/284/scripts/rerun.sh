#!/bin/bash
# Rerun the #284 Phase B measurements and G-code comparisons from the evidence alone.
#
# Inputs (nothing else is needed):
#   MASTER  a slic3r-app-launcher built from master 3eb457e631
#   FIX     a slic3r-app-launcher built from the fix (6f11c30b42, or 126bc156e6 for the first round)
#   the generated models: python3 -B scripts/gen284.py models   (trimesh and manifold3d; checked by models/sha256.txt)
#   the test models of the source tree: SRC=<source root> (tests/data/*.obj, seam_test_object.3mf)
# Run from evidence/284. Every run has a 24 GB address-space limit and a timeout (scripts/bounded.py); run it inside
# a memory cgroup as well (for example systemd-run --user --scope -p MemoryMax=20G).
#
# The original jobs (phaseB.sh, corpus.sh) moved an existing build tree between commits with a patch; that is the same
# as building the two commits.
set -u
: "${MASTER:?}" "${FIX:?}" "${SRC:?}"
O=rerun; rm -rf $O; mkdir -p $O/l $O/samples $O/g/master $O/g/fix
export HOME=$PWD/$O/home; mkdir -p $HOME
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
CORE=(--printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm SPEED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4")
run() { local who=$1 n=$2; shift 2; local l=$MASTER; [ $who = fix ] && l=$FIX
  BOUNDED_SAMPLE=$O/samples/$who-$n.rss python3 -B scripts/bounded.py "$who-$n" 900 24 $O/l/$who-$n.log -- $l --no-binary-gcode --export-gcode "$@" -o $O/g/$who/$n.gcode >> $O/runs.jsonl; }
for who in master fix; do
  # memory (results/phaseB/runs.jsonl)
  for m in bin_s6 bin_s12 bin_s24 bin_s24_h40 bin_s24_h60 holes_16; do
    run $who mem-$m "${MK3S[@]}" --arc-fitting disabled --skirts 0 --center 125,105 models/$m.stl
  done
  for sp in aligned rear random nearest; do
    # large bins (results/phaseB-r1)
    for m in bin_s12 bin_s24 bin_s24_h40; do
      run $who large-$m-$sp "${MK3S[@]}" --arc-fitting disabled --skirts 0 --seam-position $sp --center 125,105 models/$m.stl
    done
    # corpus (results/phaseB/compare.md)
    run $who mk3s-bin_s6-$sp "${MK3S[@]}" --seam-position $sp --center 125,105 models/bin_s6.stl
    run $who mk3s-holes_16-$sp "${MK3S[@]}" --seam-position $sp --center 125,105 models/holes_16.stl
    run $who mk3s-cell_x9-$sp "${MK3S[@]}" --seam-position $sp --duplicate 9 models/cell_s24.stl
    for m in 20mm_cube A cube_with_hole cube_with_concave_hole frog_legs extruder_idler overhang V; do
      run $who core-$m-$sp "${CORE[@]}" --seam-position $sp $SRC/tests/data/$m.obj
    done
  done
  run $who proj-seam_test_object $SRC/tests/data/seam_test_object.3mf
done
rm -f $O/g/*/mem-*.gcode
python3 -B scripts/compare.py $O/g/master $O/g/fix > $O/compare.md
python3 -B scripts/peaks.py $O > $O/peaks.tsv
echo "done: $O/compare.md, $O/runs.jsonl"
