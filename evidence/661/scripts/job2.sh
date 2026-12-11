#!/usr/bin/env bash
# #661, part 2. The source is the PR head. evidence-661/cli-fix.patch is the change of the CLI
# teardown; "before" for the CLI test is the head with that change reversed (the file as on master).
set -u
B=build
E=evidence-661
O=$E/out
mkdir -p $O/before $O/after
clean() { sed -e "s#$PWD/##g" -e "s#$PWD#.#g"; }
# The synced files keep their mtimes: make sure the changed ones are rebuilt.
touch $(cat $E/changed-files.txt)

echo "== before: CLI teardown as on master"
git apply -R $E/cli-fix.patch || exit 1
cmake --build $B -j8 --target slic3r-app-cli-tests > $E/build-cli-before.log 2>&1 || { grep -m5 -A10 "error:" $E/build-cli-before.log; exit 1; }
for i in 1 2 3 4 5; do
    $B/src/slic3r-app-cli/slic3r-app-cli-tests "[CLIRuntime]" > $O/before/cli-runtime-$i.txt 2>&1
    echo "exit code: $?" >> $O/before/cli-runtime-$i.txt
done
clean < $O/before/cli-runtime-1.txt > $O/before/cli-runtime.txt
grep -h "exit code" $O/before/cli-runtime-*.txt | sort | uniq -c > $O/before/cli-runtime-5-runs.txt
rm -f $O/before/cli-runtime-[0-9].txt
cat $O/before/cli-runtime.txt $O/before/cli-runtime-5-runs.txt

echo "== after: the PR head"
git apply $E/cli-fix.patch || exit 1
touch src/slic3r-app-cli/src/Slic3r/App/CLI/CLIRuntime.cpp
cmake --build $B -j8 > $E/build-after.log 2>&1 || { grep -m5 -A10 "error:" $E/build-after.log; exit 1; }
run5() {
    local name=$1 bin=$2 filter=$3
    for i in 1 2 3 4 5; do
        $bin "$filter" > $O/after/$name-$i.txt 2>&1
        echo "exit code: $?" >> $O/after/$name-$i.txt
    done
    clean < $O/after/$name-1.txt > $O/after/$name.txt
    grep -h "exit code" $O/after/$name-*.txt | sort | uniq -c > $O/after/$name-5-runs.txt
    rm -f $O/after/$name-[0-9].txt
    cat $O/after/$name.txt $O/after/$name-5-runs.txt
}
run5 platform-tests $B/src/slic3r-platform/slic3r-platform-tests "[PlatformServices],[JobManager]"
run5 cli-runtime $B/src/slic3r-app-cli/slic3r-app-cli-tests "[CLIRuntime]"

echo "== desktop exit"
bash $E/gui-exit.sh $B/src/slic3r-app-launcher/slic3r-app-launcher $E/gui > $O/after/desktop-exit.txt 2>&1
cat $O/after/desktop-exit.txt

echo "== full ctest"
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest --test-dir $B -j4 --output-on-failure > $E/ctest-raw.log 2>&1
echo "ctest exit code: $?" >> $E/ctest-raw.log
clean < $E/ctest-raw.log | grep -E "Test +#|tests passed|tests failed|Total Test time|ctest exit code|\*\*\*" > $O/after/ctest-summary.txt
cat $O/after/ctest-summary.txt
echo "== done"
