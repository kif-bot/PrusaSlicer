#!/usr/bin/env bash
# #642 review round 1. Run from the source root, which holds the previous PR head df0032c0fa plus
# r1.patch, the round 1 change; tests.patch is its test part. DEPS_PREFIX: the dependencies.
#  1. After: configure and build all. Focused tests repeated, alone and two at a time under load,
#     the new destroyed-service test under load, desktop exit, printer list parse time, full ctest.
#  2. The previous head (r1.patch reversed): its old test "does not call back after the service is
#     destroyed" under load.
#  3. Before: the previous head plus the new tests (without the new Response::cancelled checks).
set -u
B=build
E=evidence-642-r1
O=$E/out
TESTS=$B/src/slic3r-shared/slic3r-shared-tests
DESTROYED="A printer list request does not call back after the service is destroyed"
mkdir -p $O/before $O/after
clean() { sed -e "s#$PWD/##g" -e "s#$PWD#.#g"; }
# runn <dir> <name> <filter> <runs>: one output kept, exit codes counted.
runn() {
    local dir=$1 name=$2 filter=$3 n=$4
    mkdir -p $O/$dir/runs-$name
    for i in $(seq 1 $n); do
        $TESTS "$filter" > $O/$dir/runs-$name/$i.txt 2>&1
        echo "exit code: $?" >> $O/$dir/runs-$name/$i.txt
    done
    clean < $O/$dir/runs-$name/1.txt > $O/$dir/$name.txt
    # Keep one failing output, if any.
    local failed
    failed=$(grep -L "exit code: 0" $O/$dir/runs-$name/*.txt | head -1)
    [ -n "$failed" ] && clean < "$failed" > $O/$dir/$name-failed-run.txt
    grep -h "exit code" $O/$dir/runs-$name/*.txt | sort | uniq -c > $O/$dir/$name-$n-runs.txt
    rm -rf $O/$dir/runs-$name
    echo "$dir/$name: $(tr '\n' ' ' < $O/$dir/$name-$n-runs.txt)"
}
# Eight busy loops, more than the CPUs of the job, while the given command runs.
under_load() {
    local pids=()
    for i in 1 2 3 4 5 6 7 8; do
        (while :; do :; done) &
        pids+=($!)
    done
    "$@"
    kill "${pids[@]}"
    wait "${pids[@]}" 2>/dev/null
}
# The same test in two processes at a time.
two_parallel() {
    local dir=$1 name=$2 filter=$3 n=$4
    runn $dir $name-a "$filter" $n &
    local a=$!
    runn $dir $name-b "$filter" $n &
    local b=$!
    wait $a $b
}

echo "== 1. after: the previous head plus r1.patch"
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="${DEPS_PREFIX:?set DEPS_PREFIX to the dependencies prefix}" > $E/cfg.log 2>&1 \
    || { tail -30 $E/cfg.log; exit 1; }
cmake --build $B -j8 > $E/build-after.log 2>&1 || { grep -m5 -A10 "error:" $E/build-after.log; exit 1; }
runn after connect-printer-service "[ConnectPrinterService]" 200
runn after http-request-jobs "[HttpRequestJobs]" 200
under_load two_parallel after connect-printer-service-loaded "[ConnectPrinterService]" 200
under_load two_parallel after http-request-jobs-loaded "[HttpRequestJobs]" 200
under_load two_parallel after destroyed-service-loaded "$DESTROYED" 200

echo "== desktop exit"
mkdir -p $E/gui
bash $E/gui-exit.sh $B/src/slic3r-app-launcher/slic3r-app-launcher $E/gui > $O/after/desktop-exit.txt 2>&1
cat $O/after/desktop-exit.txt

echo "== printer list parse time"
g++ -O2 -std=c++20 -I"$DEPS_PREFIX/include" -o $E/bench-printer-list $E/bench-printer-list.cpp \
    > $E/bench-build.log 2>&1 && $E/bench-printer-list | tee $O/after/printer-list-parse-time.txt

echo "== full ctest"
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest --test-dir $B -j4 --output-on-failure > $E/ctest-raw.log 2>&1
echo "ctest exit code: $?" >> $E/ctest-raw.log
clean < $E/ctest-raw.log | grep -E "Test +#|tests passed|tests failed|Total Test time|ctest exit code|\*\*\*" > $O/after/ctest-summary.txt
cat $O/after/ctest-summary.txt

echo "== 2. the old destroyed-service test under load, on the previous head"
git apply -R $E/r1.patch || exit 1
cmake --build $B -j8 --target slic3r-shared-tests > $E/build-head.log 2>&1 || { grep -m5 -A10 "error:" $E/build-head.log; exit 1; }
under_load two_parallel before old-destroyed-service-loaded "$DESTROYED" 200

echo "== 3. before: the previous head plus the new tests"
git apply $E/tests.patch || exit 1
F=src/slic3r-shared/test/Slic3r/Biz/Network/HttpRequestJobsTests.cpp
sed -i '/response\.cancelled/d' $F
cmake --build $B -j8 --target slic3r-shared-tests > $E/build-before.log 2>&1 || { grep -m5 -A10 "error:" $E/build-before.log; exit 1; }
runn before connect-printer-service "[ConnectPrinterService]" 5
runn before http-request-jobs "[HttpRequestJobs]" 5
echo "==> Done."
