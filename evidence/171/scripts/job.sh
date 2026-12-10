P=${DEPS_PREFIX:?set to the dependencies prefix}; T=build-u26/tests/fff_print/fff_print_tests
t() { for i in 1 2 3; do echo "### run $i"; $T "Adaptive cubic infill of each region*" 2>&1 | grep -E "FAILED|CHECK|with expansion|==|passed|failed"; done; }
cp -r c171/master/. .
cmake -S . -B build-u26 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$P > cfg.log 2>&1 && cmake --build build-u26 -j16 > build.log 2>&1; echo build-master=$?
t > test-master.txt
bash c171/corpus.sh corpus-master
cp -r c171/fix/. .
cmake --build build-u26 -j16 > build2.log 2>&1; echo build-fix=$?
t > test-head.txt
bash c171/corpus.sh corpus-fix
export HOME=$PWD/.th; mkdir -p $HOME; export DISPLAY=:96 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :96 -screen 0 1600x1000x24 -nolisten tcp & X=$!; sleep 1
ctest --test-dir build-u26 -j16 --output-on-failure > ctest.log 2>&1; echo ctest=$?; tail -3 ctest.log; kill $X
cat test-master.txt test-head.txt
md5sum corpus-master/*.gcode corpus-fix/*.gcode
