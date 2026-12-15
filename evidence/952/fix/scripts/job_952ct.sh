#!/bin/bash
# #952 fix check, part 2: rerun the two ctest suites that hit the 1800 s ctest timeout in
# job_952fix.sh while the build server was overloaded. No build: the same build tree
# (named cache at /build) as job_952fix.sh, checked by the launcher hash. One suite at a time
# (-j1): the first run of this job (-j2) was killed by systemd-oomd for memory pressure on the server.
set -u
B=/build; L=$B/src/slic3r-app-launcher/slic3r-app-launcher
O=e33/out952ct; mkdir -p "$O"
sha256sum "$L" | cut -c1-64 > "$O/launcher.sha256"
for t in slic3r-shared-tests slic3r-app-cli-tests; do
  f=$(find "$B" -type f -name "$t" -perm -u+x | head -1)
  [ -n "$f" ] && echo "$(sha256sum "$f" | cut -c1-64)  $t"
done > "$O/test_binaries.sha256"
nproc > "$O/nproc.txt"; cat /proc/loadavg > "$O/loadavg_before.txt"
(cd $B && timeout 7800 ctest -R '^(slic3r-shared-tests|slic3r-app-cli-tests)$' -j1 --timeout 3600 --output-on-failure) > "$O/ctest.log" 2>&1
echo "ctest exit $?" >> "$O/ctest.log"
cat /proc/loadavg > "$O/loadavg_after.txt"
echo "==> job_952ct done"
