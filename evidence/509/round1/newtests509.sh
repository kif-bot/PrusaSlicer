# Runs the tests added or changed in review round 1 of #509; $1 names the output file.
set -u
B=$(find build-prusaslicer3-u26 -name slic3r-shared-tests -type f -perm -u+x | head -1)
mkdir -p evidence-509
O=evidence-509/$1
: > $O
run() { echo "== $*" >> $O; "$B" "$@" --reporter compact >> $O 2>&1; echo "exit=$?" >> $O; }
run "A named pipe is written through and stays a pipe"
run "A folder is not replaced"
run "Writing a file whose written data cannot replace it is no write error"
run "write_string and write_file"
run "A preset which cannot be saved stays as it was" -c "saving the changes when another print preset is selected, the file written aside cannot be published"
run "A preset which cannot be saved stays as it was"
run "PresetUpdater keeps the stored sources when they cannot be written"
run "A copy onto an empty folder fails and keeps the folder"
run "Text styles which cannot be stored keep the stored file"
grep -E '^==|^exit=|test cases|All tests passed' $O
