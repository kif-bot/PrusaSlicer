T=build-u26/tests/fff_print/fff_print_tests
t() { for i in 1 2 3; do echo "### run $i"; $T "Painted fuzzy skin stays on the painted walls" 2>&1 | grep -E "FAILED|CHECK|REQUIRE|with expansion|^  |perimeter loop|passed|failed"; done; }
cp tests/fff_print/test_perimeters.cpp.new tests/fff_print/test_perimeters.cpp
cp -r c173/master/. .
cmake --build build-u26 -j16 --target fff_print_tests > build3.log 2>&1; echo build-master=$?
t > test-master.txt
cp -r c173/fix/. .
cmake --build build-u26 -j16 --target fff_print_tests > build4.log 2>&1; echo build-fix=$?
t > test-head.txt
cat test-master.txt test-head.txt
