#!/bin/sh
# Runs each new test case separately with a timeout; writes one log per case.
cd "$(dirname "$0")/.."
BIN=build-u26/src/slic3r-shared/slic3r-shared-tests
OUT=evidence-497/out
mkdir -p "$OUT"
whoami > "$OUT/user.txt"
i=0
while IFS= read -r name; do
  i=$((i+1))
  timeout 60 "$BIN" "$name" > "$OUT/case$i.log" 2>&1
  echo "EXIT=$?" >> "$OUT/case$i.log"
done <<'LIST'
A failed print host job reports the failure and releases the next job to the same host
Cancelling a job that waits for an earlier job to the same host does not wait for it
Closing the jobs at exit does not wait for a job that waits for an earlier job
A copied file has the content of the source and no temporary file is left
A copy that cannot be renamed into place reports why and leaves no temporary file
A target folder that refuses the existence check is reported\, not thrown
A failed copy keeps a file that already had the temporary name
A failed copy keeps a symbolic link that had the temporary name
LIST
echo DONE > "$OUT/done.txt"
