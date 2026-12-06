#!/bin/bash
# Usage: run-tests.sh <slic3r-shared-tests executable>
# Runs each reproducer test case on its own (an abort ends only that run) and prints the outcome.
B=$1
for t in \
  "A 3MF store which cannot store an object keeps the previous file" \
  "A 3MF store on a full disk keeps the previous file" \
  "A failed project save keeps the project as it was and reports why" \
  "A project which cannot be stored keeps the previous file" \
  "A failed project backup does not end the application and later backups still run" \
  "Project backups without a backup folder do not end the application" \
  "Closing with a damaged backup folder does not end the application" \
  "A crashed project which cannot be discarded does not end the application"
do
  echo "### $t"
  timeout 120 "$B" "$t" > t.log 2>&1; rc=$?
  echo "exit code: $rc"
  grep -a -E "FAILED|due to|because|with message|^  [A-Za-z:_]+$|what\(\)|terminate called|test cases|^  CHECK|^  REQUIRE|^All tests" t.log \
    | grep -av "^\[20" | LC_ALL=C sed 's/[\x80-\xff]/?/g' | sed -E 's#^.*/(src/slic3r-shared/test/)#\1#' | cut -c1-160 | head -16
  # the message of an unexpected exception is on the line after "with message:"
  grep -a -A1 "with message:" t.log | grep -av "with message:\|^--" | sed -E 's#/tmp/[^ "]*#<temp>#g' | cut -c1-160 | head -3
  echo
done
rm -f t.log
