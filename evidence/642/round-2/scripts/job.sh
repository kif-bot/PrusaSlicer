#!/usr/bin/env bash
# #642 review round 2. Run from the source root, which holds the round 2 head. DEPS_PREFIX: the
# install prefix of the dependencies. Builds only slic3r-shared-tests.
#  1. After: the focused tests repeated, alone and two at a time under load.
#  2. Before: curl-cancel-error-mutation.patch applied (HttpCurl calls on_error for a cancelled
#     request), the new test against the real HttpCurl.
set -u
B=build
E=evidence-642-r2
O=$E/out
mkdir -p $O/before $O/after
clean() { sed -e "s#$PWD/##g" -e "s#$PWD#.#g"; }
# runn <dir> <name> <filter> <runs>: one output kept, exit codes counted.
runn() {
    local dir=$1 name=$2 filter=$3 n=$4
    mkdir -p $O/$dir/runs-$name
    for i in $(seq 1 $n); do
        timeout 300 $TESTS "$filter" > $O/$dir/runs-$name/$i.txt 2>&1
        echo "exit code: $?" >> $O/$dir/runs-$name/$i.txt
    done
    clean < $O/$dir/runs-$name/1.txt > $O/$dir/$name.txt
    grep -h "exit code" $O/$dir/runs-$name/*.txt | sort | uniq -c > $O/$dir/$name-$n-runs.txt
    rm -rf $O/$dir/runs-$name
    echo "$dir/$name: $(tr '\n' ' ' < $O/$dir/$name-$n-runs.txt)"
}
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
two_parallel() {
    local dir=$1 name=$2 filter=$3 n=$4
    runn $dir $name-a "$filter" $n &
    local a=$!
    runn $dir $name-b "$filter" $n &
    local b=$!
    wait $a $b
}
FOCUSED="[HttpRequestJobs],[ConnectPrinterService]"
CURL="A request job reports a real request which its progress callback cancels as cancelled"

echo "== 1. after: the round 2 head"
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="${DEPS_PREFIX:?set DEPS_PREFIX to the dependencies prefix}" > $E/cfg.log 2>&1 \
    || { tail -30 $E/cfg.log; exit 1; }
cmake --build $B -j8 --target slic3r-shared-tests > $E/build-after.log 2>&1 || { grep -m5 -A10 "error:" $E/build-after.log; exit 1; }
TESTS=$(find $B -type f -name slic3r-shared-tests -perm -u+x | head -1)
runn after focused "$FOCUSED" 100
under_load two_parallel after focused-loaded "$FOCUSED" 100

echo "== 2. before: HttpCurl calls on_error for a cancelled request"
git apply $E/curl-cancel-error-mutation.patch || exit 1
cmake --build $B -j8 --target slic3r-shared-tests > $E/build-before.log 2>&1 || { grep -m5 -A10 "error:" $E/build-before.log; exit 1; }
runn before curl-cancel "$CURL" 5
git apply -R $E/curl-cancel-error-mutation.patch || exit 1
echo "==> Done."
