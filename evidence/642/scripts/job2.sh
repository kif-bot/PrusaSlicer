#!/usr/bin/env bash
# #642, part 2: repeated runs of the new tests on the head and on the "before" tree.
set -u
B=build
E=evidence-642
O=$E/out
clean() { sed -e "s#$PWD/##g" -e "s#$PWD#.#g"; }
runn() {
    local dir=$1 name=$2 bin=$3 filter=$4 n=$5
    mkdir -p $O/$dir/runs
    for i in $(seq 1 $n); do
        $bin "$filter" > $O/$dir/runs/$name-$i.txt 2>&1
        echo "exit code: $?" >> $O/$dir/runs/$name-$i.txt
    done
    clean < $O/$dir/runs/$name-1.txt > $O/$dir/$name.txt
    grep -h "exit code" $O/$dir/runs/$name-*.txt | sort | uniq -c > $O/$dir/$name-$n-runs.txt
    rm -rf $O/$dir/runs
    cat $O/$dir/$name-$n-runs.txt
}
echo "== after"
runn after connect-printer-service $B/src/slic3r-shared/slic3r-shared-tests "[ConnectPrinterService]" 20
runn after http-request-jobs $B/src/slic3r-shared/slic3r-shared-tests "[HttpRequestJobs]" 20
echo "== before"
git apply -R $E/fix.patch || exit 1
touch $(cat $E/changed-files.txt) 2>/dev/null
cmake --build $B -j8 --target slic3r-shared-tests > $E/build-before2.log 2>&1 || { grep -m5 -A10 "error:" $E/build-before2.log; exit 1; }
runn before connect-printer-service $B/src/slic3r-shared/slic3r-shared-tests "[ConnectPrinterService]" 5
git apply $E/fix.patch || exit 1
touch $(cat $E/changed-files.txt)
echo "== done"
