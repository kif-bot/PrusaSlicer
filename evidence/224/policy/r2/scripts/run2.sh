#!/bin/sh
# Usage: sh evidence-224p-r2/run2.sh   (after run.sh, with the CLI test fix of 6ad6b8aade)
B=build
O=evidence-224p-r2/out
touch src/slic3r-app-cli/test/Slic3r/App/CLI/CLIConfigValidationTests.cpp
cmake --build $B -j8 > $O/head2-build.log 2>&1; echo "head2 build exit $?"
CLI=$(find $B -name 'slic3r-app-cli-tests' -type f | head -1)
$CLI "[config_validation]" > $O/head2-cli-config-validation.txt 2>&1; echo "cli [config_validation] exit $?"
ctest --test-dir $B -j4 --output-on-failure -R slic3r-app-cli-tests > $O/head2-ctest-cli.log 2>&1; echo "ctest cli exit $?"
tail -8 $O/head2-ctest-cli.log
