#!/bin/bash
# #251 step 1: build the measuring harness inside the build tree (temporary target) and run it.
set -u
E=evidence-251; B=build; R=$E/out; mkdir -p $R
C=src/slic3r-biz-cgal-algorithms/CMakeLists.txt
cp $C $E/CMakeLists.orig
cat >> $C <<'CM'
add_executable(repro251 ${CMAKE_SOURCE_DIR}/evidence-251/repro251.cpp)
target_link_libraries(repro251 PRIVATE slic3r-shared slic3r-biz-cgal-algorithms ${_cgal_tgt})
if (_opts_bad)
    target_compile_options(repro251 PRIVATE "${_opts_bad}")
endif()
CM
grep -m1 "CGAL_VERSION_STR\b" $(grep -E '^CGAL_DIR:' $B/CMakeCache.txt | cut -d= -f2)/../../../include/CGAL/version.h 2>/dev/null
cmake -S . -B $B > $R/configure.log 2>&1; echo "configure-exit $?"
cmake --build $B --target repro251 -j8 > $R/build.log 2>&1; rc=$?; echo "build-exit $rc"
cp $E/CMakeLists.orig $C
if [ $rc -ne 0 ]; then grep -m30 -B2 -A6 "error" $R/build.log; exit 1; fi
EXE=$(find $B -name repro251 -type f -perm -u+x | head -1); echo "exe ${EXE#$B/}"
t0=$(date +%s); timeout 3000 $EXE $R > $R/repro251.txt 2> $R/repro251.err; echo "run-exit $? $(( $(date +%s) - t0 ))s"
tail -3 $R/repro251.txt
echo "==> JOB DONE"
