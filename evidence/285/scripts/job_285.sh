#!/bin/bash
# #285 reproducer on master: GUI scenarios with the rotation gizmo, then the binary G-code side finding.
# The workdir holds the #278 head; the #278 fix is reverted so that the binaries are master's
# (it is unrelated to #285, but this keeps "master" exact). Only the desktop app pieces that the
# revert touches are rebuilt.
set -u
JOBS=${JOBS:-8}
O=${OUT285:-e33/out285}; mkdir -p $O
free -g > $O/mem_start.txt
git -c safe.directory='*' log -1 --format='%H %s' > $O/source.txt 2>/dev/null
if grep -q "if (out.size() < 3)" src/slic3r-biz-algorithms/src/Slic3r/Biz/Algorithms/ClipperUtils.cpp; then
  patch -R -p1 < e33/fix278.patch > $O/patch_revert.log 2>&1 || { echo "revert failed"; cat $O/patch_revert.log; exit 1; }
fi
! grep -q "if (out.size() < 3)" src/slic3r-biz-algorithms/src/Slic3r/Biz/Algorithms/ClipperUtils.cpp || { echo "fix still present"; exit 1; }
cmake --build /build -j"$JOBS" --target slic3r-app-launcher > $O/build.log 2>&1 || { echo "build failed"; tail -60 $O/build.log; exit 1; }
L=$(find /build -name slic3r-app-launcher -type f -perm -u+x | head -1)
sha256sum "$L" > $O/launcher.sha256
python3 -B e33/scripts/gen285.py e33/models285 > $O/gen.log 2>&1
for s in ${SCEN:-x45 layflat_x45 y45 dialog_x45}; do
  t0=$SECONDS
  timeout -k 30 900 python3 -B e33/scripts/gui285b.py "$L" $s $O/gui-$s e33/models285 > $O/gui-$s.out 2>&1; rc=$?
  echo "$s: exit $rc, $((SECONDS - t0)) s, $(tail -1 $O/gui-$s.out)"
  rm -rf $O/gui-$s/home
done
# A fresh load of what the app saved: the CLI slices the saved project as it is.
for s in ${SCEN:-x45 layflat_x45 y45 dialog_x45}; do
  p=$O/gui-$s/saved.3mf; [ -s "$p" ] || continue
  (export HOME=$PWD/$O/clihome; mkdir -p $HOME; timeout 300 "$L" --no-binary-gcode -g -o $O/cli-$s.gcode "$p" > $O/cli-$s.log 2>&1)
  echo "$s: CLI reslice of saved.3mf: $(grep -c '^;Z:' $O/cli-$s.gcode 2>/dev/null) layers, last $(grep '^;Z:' $O/cli-$s.gcode 2>/dev/null | tail -1)"
  rm -f $O/cli-$s.gcode
done
[ "${SKIP_BIN:-0}" = 1 ] && { echo "==> job_285 done"; exit 0; }
L297=$(find /build297 -name prusa-slicer -type f -perm -u+x 2>/dev/null | head -1)
(cd e33 && bash scripts/bin285.sh "$L" out285/bin "${L297:+$L297}") > $O/bin.out 2>&1
cat $O/bin/summary.txt
echo "==> job_285 done"
