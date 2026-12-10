cp tests/fff_print/test_perimeters.cpp.new tests/fff_print/test_perimeters.cpp
bash c173/job2.sh
export HOME=$PWD/.th; mkdir -p $HOME; export DISPLAY=:95 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :95 -screen 0 1600x1000x24 -nolisten tcp & X=$!; sleep 1
cmake --build build-u26 -j16 > build5.log 2>&1; echo build-all=$?
ctest --test-dir build-u26 -j16 --output-on-failure > ctest.log 2>&1; echo ctest=$?; tail -n 3 ctest.log; kill $X
