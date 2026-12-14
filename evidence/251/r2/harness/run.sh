#!/bin/bash
# #251 r2. MODE bench-master|bench-old|bench-new: add the bench harness to slic3r-shared-tests and run it.
# MODE red|green: run the PR tests; green also runs the full ctest.
set -u
MODE=$1; E=evidence-251r2; B=build; R=$E/$MODE; mkdir -p $R
CM=src/slic3r-shared/CMakeLists.txt
case $MODE in bench-*)
  cp $E/Bench251Tests.cpp src/slic3r-shared/test/Slic3r/Biz/Bench251Tests.cpp
  [ "$MODE" != bench-master ] && sed -i '1i #define BENCH251_REPAIR 1' src/slic3r-shared/test/Slic3r/Biz/Bench251Tests.cpp
  [ "$MODE" = bench-new ] && sed -i "1i #define BENCH251_NEW 1" src/slic3r-shared/test/Slic3r/Biz/Bench251Tests.cpp
  grep -q Bench251Tests $CM || sed -i 's|^\( *\)test/Slic3r/Biz/ProjectSaveTests.cpp|\1test/Slic3r/Biz/Bench251Tests.cpp\n&|' $CM ;;
esac
cmake -S . -B $B > $R/configure.log 2>&1; echo "configure-exit $?"
if [ "$MODE" = green ]; then T=""; else T="--target slic3r-biz-cgal-algorithms-tests slic3r-shared-tests"; fi
cmake --build $B $T -j8 > $R/build.log 2>&1; rc=$?; echo "build-exit $rc"
if [ $rc -ne 0 ]; then grep -m20 -B2 -A8 "error" $R/build.log; exit 1; fi
CG=$(find $B -name slic3r-biz-cgal-algorithms-tests -type f -perm -u+x | head -1)
SH=$(find $B -name slic3r-shared-tests -type f -perm -u+x | head -1)
case $MODE in
bench-*)
  (cd src/slic3r-shared && ../../$SH "[.bench251]" --durations yes > ../../$R/bench.txt 2>&1); echo "bench-exit $?"
  grep "BENCH251\|SWEEP251" $R/bench.txt
  if [ "$MODE" = bench-new ]; then
    (cd src/slic3r-biz-cgal-algorithms && ../../$CG "[MergeObjectVolumes],[MeshBoolean]" --durations yes > ../../$R/cgal-tests.txt 2>&1); echo "cgal-tests-exit $?"
    (cd src/slic3r-shared && ../../$SH "[MeshExportLogic]" --durations yes > ../../$R/shared-tests.txt 2>&1); echo "shared-tests-exit $?"
    tail -4 $R/cgal-tests.txt; tail -4 $R/shared-tests.txt; grep -B3 -A12 "FAILED" $R/shared-tests.txt $R/cgal-tests.txt | head -80
  fi
  # restore the tree for later syncs
  sed -i '/Bench251Tests.cpp/d' $CM; rm -f src/slic3r-shared/test/Slic3r/Biz/Bench251Tests.cpp ;;
*)
  (cd src/slic3r-biz-cgal-algorithms && ../../$CG "[MergeObjectVolumes],[MeshBoolean]" --durations yes > ../../$R/cgal-tests.txt 2>&1); echo "cgal-tests-exit $?"
  (cd src/slic3r-shared && ../../$SH "[MeshExportLogic]" --durations yes > ../../$R/shared-tests.txt 2>&1); echo "shared-tests-exit $?"
  tail -4 $R/cgal-tests.txt; tail -4 $R/shared-tests.txt
  if [ "$MODE" = green ]; then
    ctest --test-dir $B -j4 --output-on-failure > $R/ctest.txt 2>&1; echo "ctest-exit $?"; tail -15 $R/ctest.txt
  fi ;;
esac
echo "==> JOB DONE"
