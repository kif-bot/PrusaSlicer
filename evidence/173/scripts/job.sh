P=${DEPS_PREFIX:?set to the dependencies prefix}; T=build-u26/tests/fff_print/fff_print_tests; L=build-u26/src/slic3r-app-launcher/slic3r-app-launcher
t() { for i in 1 2 3; do echo "### run $i"; $T "Painted fuzzy skin stays on the painted walls" 2>&1 | grep -E "FAILED|CHECK|REQUIRE|with expansion|^  |passed|failed"; done; }
s() { mkdir -p $1; HOME=$PWD/$1/home timeout 1800 $L --export-gcode c173/m/i173.3mf --output $1/i173.gcode > $1/log.txt 2>&1; echo "slice $1 rc=$?"; }
cp -r c173/master/. .
cmake -S . -B build-u26 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$P > cfg.log 2>&1 && cmake --build build-u26 -j16 > build.log 2>&1; echo build-master=$?
t > test-master.txt; s corpus-master
cp -r c173/fix/. .
cmake --build build-u26 -j16 > build2.log 2>&1; echo build-fix=$?
t > test-head.txt; s corpus-fix
export HOME=$PWD/.th; mkdir -p $HOME; export DISPLAY=:95 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :95 -screen 0 1600x1000x24 -nolisten tcp & X=$!; sleep 1
ctest --test-dir build-u26 -j16 --output-on-failure > ctest.log 2>&1; echo ctest=$?; tail -3 ctest.log; kill $X
cat test-master.txt test-head.txt
tar czf out.tgz test-*.txt corpus-master/*.gcode corpus-fix/*.gcode
