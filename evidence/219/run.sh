#!/bin/sh
# Usage: sh evidence/219/run.sh   (run in the workdir root)
B=build
E=evidence/219
SRC="src/libslic3r/src/libslic3r/GCode/CoolingBufferConfig.cpp src/libslic3r/src/libslic3r/GCode/CoolingBufferConfig.hpp src/slic3r-domain/src/Slic3r/Domain/ConfigDefsFDM.cpp src/slic3r-shared/src/Slic3r/Biz/Config/Legacy/PrintConfig.cpp src/slic3r-shared/src/Slic3r/Biz/Config/Legacy/PrintConfig.hpp"
TOUCH="src/slic3r-app-desktop/src/Slic3r/App/Desktop/DesktopApp.cpp src/slic3r-shared/include/Slic3r/App/AppSettingsAdvanced.hpp src/slic3r-shared/src/Slic3r/App/AppSettingsAdvanced.cpp src/slic3r-shared/src/Slic3r/App/LogicalPrinterSettingsButton.cpp src/slic3r-shared/src/Slic3r/App/WelcomeDialog.cpp src/slic3r-shared/test/Slic3r/App/AppConfigPersistenceTests.cpp src/slic3r-shared/test/Slic3r/App/AppSettingsAdvancedTests.cpp src/slic3r-shared/test/Slic3r/Biz/Config/ConfigLegacyTests.cpp src/slic3r-shared/test/Slic3r/Biz/Preset/PresetEvaluatorTests.cpp tests/fff_print/test_cooling.cpp tests/fff_print/test_line_context.cpp tests/fff_print/test_perimeters.cpp $SRC"
mkdir -p $E/out
SH=$B/src/slic3r-shared/slic3r-shared-tests
run_tests() { # $1 = before|after
  FFF=$(find $B/tests -name 'fff_print_tests' -type f | head -1)
  $SH "Preset Evaluator keeps a fractional layer time of a filament" > $E/out/$1-preset-evaluator.txt 2>&1; echo "$1 preset-evaluator exit $?"
  $FFF "Cooling buffer honors a fractional layer time" > $E/out/$1-cooling.txt 2>&1; echo "$1 cooling exit $?"
  $SH "Legacy layer times keep integral and fractional values" > $E/out/$1-legacy.txt 2>&1; echo "$1 legacy exit $?"
  $SH "FDM INI roundtrip" > $E/out/$1-ini-roundtrip.txt 2>&1; echo "$1 ini-roundtrip exit $?"
}
# Before: master sources of the fix, test sources of the head.
for f in $SRC; do cp $E/master-src/$f $f; done
touch $TOUCH
cmake --build $B -j8 > $E/out/before-build.log 2>&1; echo "before build exit $?"
grep -c 'typeid(int)' src/slic3r-domain/src/Slic3r/Domain/ConfigDefsFDM.cpp
run_tests before
# After: head sources.
for f in $SRC; do cp $E/head-src/$f $f; done
touch $SRC
cmake --build $B -j8 > $E/out/after-build.log 2>&1; echo "after build exit $?"
grep -c 'typeid(int)' src/slic3r-domain/src/Slic3r/Domain/ConfigDefsFDM.cpp
run_tests after
ctest --test-dir $B -j4 --output-on-failure > $E/out/after-ctest.log 2>&1; echo "ctest exit $?"
tail -30 $E/out/after-ctest.log
