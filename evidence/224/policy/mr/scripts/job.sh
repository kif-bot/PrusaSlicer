#!/bin/bash
# Merge result of epic/24-224-sanity-warnings with master: build, the #224 and neighbouring tests, full ctest.
B=build; O=evidence-224-policy-mr/out
mkdir -p $O
touch src/libslic3r/include/libslic3r/SlicingStatus.hpp src/libslic3r/src/libslic3r/ConfigValidation.cpp src/libslic3r/src/libslic3r/GCode/ExtrusionOrder.cpp src/libslic3r/src/libslic3r/GCode/ToolOrdering.cpp src/libslic3r/src/libslic3r/GCode/ToolOrdering.hpp src/libslic3r/src/libslic3r/Print.cpp src/libslic3r/src/libslic3r/Print.hpp src/slic3r-app-cli/src/Slic3r/App/CLI/ProcessActions.cpp src/slic3r-app-cli/test/Slic3r/App/CLI/CLIConfigValidationTests.cpp src/slic3r-shared/src/Slic3r/App/DisplayStrings.cpp tests/fff_print/test_config_validation.cpp tests/fff_print/test_multi.cpp tests/fff_print/test_print.cpp tests/fff_print/test_skirt_brim.cpp 
cmake --build $B -j8 > $O/build.log 2>&1; echo "build exit $?"
FFF=$B/tests/fff_print/fff_print_tests
CLI=$(find $B -name slic3r-app-cli-tests -type f -perm -u+x | head -1)
$FFF "[Print]" > $O/print-tag.txt 2>&1; echo "[Print] exit $?"; tail -2 $O/print-tag.txt
$FFF "[ConfigValidation]" > $O/config-validation.txt 2>&1; echo "[ConfigValidation] exit $?"; tail -2 $O/config-validation.txt
$CLI "[config_validation]" > $O/cli-config-validation.txt 2>&1; echo "cli [config_validation] exit $?"; tail -2 $O/cli-config-validation.txt
$FFF -# "[#test_multi]" > $O/test-multi.txt 2>&1; echo "test_multi exit $?"; tail -2 $O/test-multi.txt
$FFF -# "[#test_skirt_brim]" > $O/test-skirt-brim.txt 2>&1; echo "test_skirt_brim exit $?"; tail -2 $O/test-skirt-brim.txt
ctest --test-dir $B -j4 --output-on-failure > $O/ctest.log 2>&1; echo "ctest exit $?"
tail -30 $O/ctest.log
