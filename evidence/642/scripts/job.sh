#!/usr/bin/env bash
# #642: before/after of the new tests, full build, full ctest and a desktop exit check.
# Run from the source root (the PR head). evidence-642/fix.patch is the fix; the "before" tree is
# the source with this patch reversed, i.e. master plus the new Connect printer service tests.
set -u
B=build
E=evidence-642
O=$E/out
PREFIX=${DEPS_PREFIX:?set it to the prefix of the dependencies}
mkdir -p $O/before $O/after
clean() { sed -e "s#$PWD/##g" -e "s#$PWD#.#g"; }
runn() {
    local dir=$1 name=$2 bin=$3 filter=$4 n=$5
    for i in $(seq 1 $n); do
        $bin "$filter" > $O/$dir/$name-$i.txt 2>&1
        echo "exit code: $?" >> $O/$dir/$name-$i.txt
    done
    clean < $O/$dir/$name-1.txt > $O/$dir/$name.txt
    grep -h "exit code" $O/$dir/$name-[0-9]*.txt | sort | uniq -c > $O/$dir/$name-$n-runs.txt
    rm -f $O/$dir/$name-[0-9]*.txt
    cat $O/$dir/$name.txt $O/$dir/$name-$n-runs.txt
}

cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$PREFIX > $E/cfg.log 2>&1 || { tail -30 $E/cfg.log; exit 1; }

echo "== before: master plus the new service tests"
git apply -R $E/fix.patch || exit 1
cmake --build $B -j8 --target slic3r-shared-tests > $E/build-before.log 2>&1 || { grep -m5 -A10 "error:" $E/build-before.log; exit 1; }
runn before connect-printer-service $B/src/slic3r-shared/slic3r-shared-tests "[ConnectPrinterService]" 5

echo "== after: the PR head"
git apply $E/fix.patch || exit 1
touch $(cat $E/changed-files.txt)
cmake --build $B -j8 > $E/build-after.log 2>&1 || { grep -m5 -A10 "error:" $E/build-after.log; exit 1; }
runn after connect-printer-service $B/src/slic3r-shared/slic3r-shared-tests "[ConnectPrinterService]" 20
runn after http-request-jobs $B/src/slic3r-shared/slic3r-shared-tests "[HttpRequestJobs]" 20

echo "== desktop exit"
bash $E/gui-exit.sh $B/src/slic3r-app-launcher/slic3r-app-launcher $E/gui > $O/after/desktop-exit.txt 2>&1
cat $O/after/desktop-exit.txt

echo "== full ctest"
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest --test-dir $B -j4 --output-on-failure > $E/ctest-raw.log 2>&1
echo "ctest exit code: $?" >> $E/ctest-raw.log
clean < $E/ctest-raw.log | grep -E "Test +#|tests passed|tests failed|Total Test time|ctest exit code|\*\*\*" > $O/after/ctest-summary.txt
cat $O/after/ctest-summary.txt
echo "== done"
