# Runs the tests added or changed in review round 2 of #509; $1 names the output file.
set -u
B=$(find build-prusaslicer3-u26 -name slic3r-shared-tests -type f -perm -u+x | head -1)
mkdir -p evidence-509
O=evidence-509/$1
: > $O
run() { echo "== $*" >> $O; timeout 120 "$B" "$@" --reporter compact >> $O 2>&1; echo "exit=$?" >> $O; }
run "A named pipe nobody reads fails at once and stays a pipe"
run "A named pipe is written through and stays a pipe"
run "Writing a file whose written data cannot replace it is no write error"
run "A preset which cannot be saved stays as it was"
grep -a -E '^==|^exit=|test cases|All tests passed' $O
