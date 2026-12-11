#!/usr/bin/env bash
# #661 review round 1. Run from the source root, which holds the round 1 head. DEPS_PREFIX: the
# install prefix of the dependencies.
#  1. After: configure and build all. Focused tests repeated, alone and two at a time under load;
#     desktop exit; full ctest.
#  2. Before, one fix at a time, the rest of the round 1 head kept:
#     - job-manager-fix.patch reversed: the re-entrancy test;
#     - downloader-fix.patch reversed: the stopped download test;
#     - cli-order-mutation.patch applied (the CLI runtime cancels the jobs after it destroyed the
#       project interactor): the CLI runtime test.
set -u
B=build
E=evidence-661-r1
O=$E/out
mkdir -p $O/before $O/after
clean() { sed -e "s#$PWD/##g" -e "s#$PWD#.#g"; }
bin() { find $B -type f -name "$1" -perm -u+x | head -1; }
# runn <dir> <name> <binary> <filter> <runs>: one output kept, exit codes counted.
runn() {
    local dir=$1 name=$2 exe=$3 filter=$4 n=$5
    mkdir -p $O/$dir/runs-$name
    for i in $(seq 1 $n); do
        timeout 300 $exe "$filter" > $O/$dir/runs-$name/$i.txt 2>&1
        echo "exit code: $?" >> $O/$dir/runs-$name/$i.txt
    done
    clean < $O/$dir/runs-$name/1.txt > $O/$dir/$name.txt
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
# The same tests in two processes at a time.
two_parallel() {
    local dir=$1 name=$2 exe=$3 filter=$4 n=$5
    runn $dir $name-a $exe "$filter" $n &
    local a=$!
    runn $dir $name-b $exe "$filter" $n &
    local b=$!
    wait $a $b
}
PLATFORM_FILTER="[JobManager],[PlatformServices]"
REENTRANT="JobManager cancels all jobs whose destruction calls back into it"
DOWNLOAD="A stopped download does not start its transfer"
CLI="The CLI runtime stops and joins its jobs when it is destroyed"

echo "== 1. after: the round 1 head"
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="${DEPS_PREFIX:?set DEPS_PREFIX to the dependencies prefix}" > $E/cfg.log 2>&1 \
    || { tail -30 $E/cfg.log; exit 1; }
cmake --build $B -j8 > $E/build-after.log 2>&1 || { grep -m5 -A10 "error:" $E/build-after.log; exit 1; }
PLATFORM=$(bin slic3r-platform-tests)
SHARED=$(bin slic3r-shared-tests)
CLITESTS=$(bin slic3r-app-cli-tests)
runn after platform $PLATFORM "$PLATFORM_FILTER" 100
runn after download $SHARED "$DOWNLOAD" 100
runn after cli-runtime $CLITESTS "$CLI" 100
under_load two_parallel after platform-loaded $PLATFORM "$PLATFORM_FILTER" 100
under_load two_parallel after download-loaded $SHARED "$DOWNLOAD" 100
under_load two_parallel after cli-runtime-loaded $CLITESTS "$CLI" 100

echo "== desktop exit"
mkdir -p $E/gui
bash $E/gui-exit.sh $B/src/slic3r-app-launcher/slic3r-app-launcher $E/gui > $O/after/desktop-exit.txt 2>&1
cat $O/after/desktop-exit.txt

echo "== full ctest"
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest --test-dir $B -j4 --output-on-failure > $E/ctest-raw.log 2>&1
echo "ctest exit code: $?" >> $E/ctest-raw.log
clean < $E/ctest-raw.log | grep -E "Test +#|tests passed|tests failed|Total Test time|ctest exit code|\*\*\*" > $O/after/ctest-summary.txt
cat $O/after/ctest-summary.txt

echo "== 2. before"
git apply -R $E/job-manager-fix.patch || exit 1
cmake --build $B -j8 --target slic3r-platform-tests > $E/build-before-jm.log 2>&1 || { grep -m5 -A10 "error:" $E/build-before-jm.log; exit 1; }
runn before reentrant $PLATFORM "$REENTRANT" 5
git apply $E/job-manager-fix.patch || exit 1

git apply -R $E/downloader-fix.patch || exit 1
cmake --build $B -j8 --target slic3r-shared-tests > $E/build-before-dl.log 2>&1 || { grep -m5 -A10 "error:" $E/build-before-dl.log; exit 1; }
runn before download $SHARED "$DOWNLOAD" 5
git apply $E/downloader-fix.patch || exit 1

git apply $E/cli-order-mutation.patch || exit 1
cmake --build $B -j8 --target slic3r-app-cli-tests > $E/build-before-cli.log 2>&1 || { grep -m5 -A10 "error:" $E/build-before-cli.log; exit 1; }
runn before cli-runtime-order-mutation $CLITESTS "$CLI" 5
git apply -R $E/cli-order-mutation.patch || exit 1
echo "==> Done."
