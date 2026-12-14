#!/bin/bash
# #249/#250 step 1: build the measuring harness against the OCCT of the build and run it.
set -u
E=evidence-249; B=build; R=$E/out3; mkdir -p $R
OCC=$(grep -E '^OpenCASCADE_DIR:' $B/CMakeCache.txt | cut -d= -f2)
echo "OpenCASCADE_DIR from cache: ${OCC##*/deps/}"
PREFIX=$(cd "$OCC" && while [ ! -d include/opencascade ] && [ "$PWD" != / ]; do cd ..; done; pwd)
INC=$PREFIX/include/opencascade; LIB=$PREFIX/lib
ls $INC/Standard_Version.hxx && grep -m1 "OCC_VERSION_COMPLETE" $INC/Standard_Version.hxx
LIBS=""; for l in TKXDESTEP TKSTEP TKSTEP209 TKSTEPAttr TKSTEPBase TKXCAF TKXSBase TKVCAF TKCAF TKLCAF TKCDF TKV3d TKService TKMesh TKBO TKPrim TKHLR TKShHealing TKTopAlgo TKGeomAlgo TKBRep TKGeomBase TKG3d TKG2d TKMath TKernel; do LIBS="$LIBS -l$l"; done
g++ -std=c++17 -O2 -I$INC $E/measure_step.cpp -o $E/measure_step -L$LIB -Wl,--start-group $LIBS -Wl,--end-group -lpthread -ldl > $R/compile.log 2>&1; rc=$?; echo "compile-exit $rc"
if [ $rc -ne 0 ]; then
  g++ -std=c++17 -O2 -I$INC $E/measure_step.cpp -o $E/measure_step -L$LIB -Wl,--start-group $LIBS -Wl,--end-group -lX11 -lGL -lEGL -lpthread -ldl > $R/compile2.log 2>&1; echo "compile2-exit $?"; grep -m20 "undefined\|error" $R/compile2.log
fi
for f in $E/in/*.step; do
  n=$(basename $f .step)
  t0=$(date +%s); MEASURE_VARIANTS=0,1,2,3,4,5,6 timeout 900 $E/measure_step $f > $R/$n.txt 2> $R/$n.err; rc=$?; echo "$n exit $rc $(( $(date +%s) - t0 ))s"
  for v in 7 8; do
    t0=$(date +%s); MEASURE_VARIANTS=$v timeout 300 $E/measure_step $f > $R/$n-v$v.txt 2> $R/$n-v$v.err; rc=$?; echo "$n variant $v exit $rc $(( $(date +%s) - t0 ))s"
  done
done
echo "== the application (CLI --info), with the wrapper next to the launcher as in a package"
L=$B/src/slic3r-app-launcher
ls -la $B/src/OCCTWrapper.so
COPIED=0; if [ ! -e $L/OCCTWrapper.so ]; then cp $B/src/OCCTWrapper.so $L/OCCTWrapper.so && COPIED=1; fi
export HOME=$PWD/$R/home; mkdir -p $HOME
for f in $E/in/*.step $E/ref/*.stl; do
  n=$(basename $f)
  t0=$(date +%s); timeout 900 $L/slic3r-app-launcher --info $f > $R/info-$n.txt 2> $R/info-$n.err; rc=$?; echo "info $n exit $rc $(( $(date +%s) - t0 ))s"
done
[ $COPIED = 1 ] && rm -f $L/OCCTWrapper.so
echo "==> JOB DONE"
