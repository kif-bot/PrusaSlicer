#!/usr/bin/env bash
# #661 review round 1, part 2: the stopped download test again, after job.sh, with its progress
# tracker marked as started (before, a queued progress update of the unfixed run hit an assertion
# when the test closed the dispatcher, after the checks had failed). Run from the source root.
#  1. After: the test repeated, alone and two at a time under load.
#  2. Before: downloader-fix.patch reversed.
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
DOWNLOAD="A stopped download does not start its transfer"
cmake --build $B -j8 --target slic3r-shared-tests > $E/build-after-2.log 2>&1 || { grep -m5 -A10 "error:" $E/build-after-2.log; exit 1; }
SHARED=$(bin slic3r-shared-tests)
runn after download $SHARED "$DOWNLOAD" 100
under_load two_parallel after download-loaded $SHARED "$DOWNLOAD" 100
git apply -R $E/downloader-fix.patch || exit 1
cmake --build $B -j8 --target slic3r-shared-tests > $E/build-before-dl-2.log 2>&1 || { grep -m5 -A10 "error:" $E/build-before-dl-2.log; exit 1; }
runn before download $SHARED "$DOWNLOAD" 5
git apply $E/downloader-fix.patch || exit 1
echo "==> Done."
