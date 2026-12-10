P=${DEPS_PREFIX:?set to the dependencies prefix}; T=build-u26/tests/fff_print/fff_print_tests; U=build-u26/src/slic3r-biz-algorithms/slic3r-biz-algorithms-tests; L=build-u26/src/slic3r-app-launcher/slic3r-app-launcher
t() { for i in 1 2 3; do echo "### run $i"; $T "PrintObject: A height range with a layer height overrides*" 2>&1 | grep -E "FAILED|CHECK|with expansion|^  [0-9.]|passed|failed" | head -12; done; }
s() { mkdir -p $1; for n in i170-vlh-range i170-range i170-vlh; do HOME=$PWD/$1/home-$n timeout 1800 $L --export-gcode c170/m/$n.3mf --output $1/$n.gcode > $1/$n.log 2>&1; echo "slice $1/$n rc=$?"; done; }
cp -r c170/master/. .
cmake -S . -B build-u26 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$P > cfg.log 2>&1 && cmake --build build-u26 -j16 > build.log 2>&1; echo build-master=$?
t > test-master.txt; s corpus-master
cp -r c170/fix/. .
cmake -S . -B build-u26 > cfg2.log 2>&1 && cmake --build build-u26 -j16 > build2.log 2>&1; echo build-fix=$?
t > test-head.txt; $U "[layer-height]" > unit-head.txt 2>&1; tail -2 unit-head.txt; s corpus-fix
export HOME=$PWD/.th; mkdir -p $HOME; export DISPLAY=:94 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :94 -screen 0 1600x1000x24 -nolisten tcp & X=$!; sleep 1
ctest --test-dir build-u26 -j16 --output-on-failure > ctest.log 2>&1; echo ctest=$?; tail -3 ctest.log; kill $X
cat test-master.txt test-head.txt
tar czf out.tgz test-*.txt unit-head.txt corpus-master/*.gcode corpus-fix/*.gcode
