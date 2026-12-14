#!/bin/bash
# #249/#250 step 1: build the measuring harness against the OCCT of the build and run it.
set -u
E=evidence-249; B=build; R=$E/out4; mkdir -p $R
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
f=$E/in/250-nozzle-block.step; n=250-nozzle-block
for v in 7 8 9; do
  t0=$(date +%s); MEASURE_VARIANTS=$v timeout 300 $E/measure_step $f > $R/$n-v$v.txt 2> $R/$n-v$v.err; rc=$?; echo "$n variant $v exit $rc $(( $(date +%s) - t0 ))s"
done
echo "==> JOB DONE"
