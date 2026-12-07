# Runs the tests added in review round 2 of #532; $1 names the output file.
set -u
B=$(find build-prusaslicer3-u26 -name slic3r-shared-tests -type f -perm -u+x | head -1)
mkdir -p evidence-532
O=evidence-532/$1
: > $O
run() { echo "== $*" >> $O; "$B" "$@" --reporter compact >> $O 2>&1; echo "exit=$?" >> $O; }
run "A printer in a folder which allows no new files is saved in place"
run "The temporary file of a write is told apart from other files"
run "A project in a folder which allows no new files is not written in place"
run "A secret file in a folder which allows no new files is written in place"
grep -a -E '^==|^exit=|test cases|All tests passed|No test cases matched' $O
