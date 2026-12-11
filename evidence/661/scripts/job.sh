#!/usr/bin/env bash
# #661: before/after of the new tests, full build, full ctest and a desktop exit check.
# Run from the source root. evidence-661/fix.patch is the fix (production code and the job
# manager test); the "before" tree is the source with this patch reversed, i.e. master plus the
# new platform services test.
set -u
B=build
E=evidence-661
O=$E/out
PREFIX=${DEPS_PREFIX:?set it to the prefix of the dependencies}
mkdir -p $O/before $O/after
clean() { sed -e "s#$PWD/##g" -e "s#$PWD#.#g"; }

cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$PREFIX > $E/cfg.log 2>&1 || { tail -30 $E/cfg.log; exit 1; }

echo "== before: master plus the new test"
git apply -R $E/fix.patch || exit 1
cmake --build $B -j8 --target slic3r-platform-tests > $E/build-before.log 2>&1 || { grep -m5 -A10 "error:" $E/build-before.log; exit 1; }
for i in 1 2 3 4 5; do
    $B/src/slic3r-platform/slic3r-platform-tests "[PlatformServices]" > $O/before/platform-services-$i.txt 2>&1
    echo "exit code: $?" >> $O/before/platform-services-$i.txt
done
clean < $O/before/platform-services-1.txt > $O/before/platform-services.txt
grep -h "exit code" $O/before/platform-services-*.txt | sort | uniq -c > $O/before/platform-services-5-runs.txt
rm -f $O/before/platform-services-[0-9].txt
cat $O/before/platform-services.txt $O/before/platform-services-5-runs.txt

echo "== after: the PR head"
git apply $E/fix.patch || exit 1
touch $(grep '^+++ b/' $E/fix.patch | sed 's#^+++ b/##')
cmake --build $B -j8 > $E/build-after.log 2>&1 || { grep -m5 -A10 "error:" $E/build-after.log; exit 1; }
for i in 1 2 3 4 5; do
    $B/src/slic3r-platform/slic3r-platform-tests "[PlatformServices],[JobManager]" > $O/after/platform-tests-$i.txt 2>&1
    echo "exit code: $?" >> $O/after/platform-tests-$i.txt
done
clean < $O/after/platform-tests-1.txt > $O/after/platform-tests.txt
grep -h "exit code" $O/after/platform-tests-*.txt | sort | uniq -c > $O/after/platform-tests-5-runs.txt
rm -f $O/after/platform-tests-[0-9].txt
cat $O/after/platform-tests.txt $O/after/platform-tests-5-runs.txt

echo "== desktop exit"
bash $E/gui-exit.sh $B/src/slic3r-app-launcher/slic3r-app-launcher $E/gui > $O/after/desktop-exit.txt 2>&1
cat $O/after/desktop-exit.txt

echo "== full ctest"
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest --test-dir $B -j4 --output-on-failure > $E/ctest-raw.log 2>&1
echo "ctest exit code: $?" >> $E/ctest-raw.log
clean < $E/ctest-raw.log | grep -E "Test +#|tests passed|tests failed|Total Test time|ctest exit code|\*\*\*" > $O/after/ctest-summary.txt
cat $O/after/ctest-summary.txt
echo "== done"
