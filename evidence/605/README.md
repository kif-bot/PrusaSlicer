# #605: Stack size of the job threads

Builds: Linux, Release. Before: commit 4d54ec77d2 (master e508c22b29 plus the new tests). After: commit e576ad7f59 (the fix). The tests of the reported surface workflows are added on top in 880c286a03.

## Stack of a job with the 512 kB default of macOS

The test "JobManager job has a stack of at least 4 MB" sets the default stack size of new threads to 512 kB, which is what a secondary thread gets on macOS. It does this with `pthread_setattr_default_np` (glibc) and keeps the other defaults. It then reads the stack size of a running job thread.

| | Before | After |
|---|---|---|
| Stack of the job thread | 524288 bytes (512 kB), FAILED | at least 4 MB, passed |

- `before-slic3r-platform-tests.txt`: `slic3r-platform-tests "[JobManager]"` before the fix.
- `after-slic3r-platform-tests.txt`: all platform tests after the fix (106 assertions in 21 test cases). This includes "JobManager job keeps a larger default stack of the platform", which sets a 16 MB default and measures a running job.
- `after-ctest.txt`: full ctest after the fix, 20/20 passed.

Threads started without a stack size (every JThread outside the jobs) start as before, on `std::thread`.

## Reported surface workflows (#118, #120)

New tests in `TextToolTests.cpp` run the reported workflows without the GUI:
- "Text modifier above a ring is updated while its projection is toggled" (#118): a ring of about 260 000 triangles, "Use surface" and "Per glyph" toggled.
- "Text on a cylinder is updated while its height and depth are edited" (#120): three heights times three depths.

Every update must finish without a job issue, with a text mesh, and with the requested projection, depth, height and per-glyph setting stored with the text.

- `before-surface-workflows.txt`: an earlier version of these tests on master e508c22b29, which also ran each workflow with the 512 kB default stack of macOS. Both pass (72 and 128 assertions). The surface cut of these workflows does not overflow even a 512 kB stack on Linux.
- `after-slic3r-shared-tests-emboss.txt`: the `[Emboss]` tests after the fix, 165 assertions in 4 test cases.

The reported crashes on macOS are not reproduced, so #118 and #120 stay open with `needs-print-test`. The 4 MB stack restores the 2.x parity for every job.
