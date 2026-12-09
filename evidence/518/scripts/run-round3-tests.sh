#!/bin/sh
# Runs the lock tests of PR #647; $1 = output prefix.
B=$(find build-prusaslicer3-u26 -name slic3r-shared-tests -type f | head -1)
"$B" '[ConcurrentSave]' > "$1-appconfig.txt" 2>&1; echo "exit code: $?" >> "$1-appconfig.txt"
"$B" '[AppServices]' > "$1-appservices.txt" 2>&1; echo "exit code: $?" >> "$1-appservices.txt"
"$B" 'A store which cannot lock the files*,Two profiles which link the same printer configurations*,The last store of the printer configurations*,Two instances which store at the same time*,A store which finds the files locked*' > "$1-presets.txt" 2>&1; echo "exit code: $?" >> "$1-presets.txt"
"$B" '[FileLock]' > "$1-filelock.txt" 2>&1; echo "exit code: $?" >> "$1-filelock.txt"
"$B" 'A file which cannot be checked for a link is not taken as a file,The test hook acts only before the replacement of its file,A link to the file stays a link' > "$1-atomicfile.txt" 2>&1; echo "exit code: $?" >> "$1-atomicfile.txt"
