# #605: Stack size of the job threads

Builds: Linux, Release. Before: commit 58861244ef (master e508c22b29 plus the new test). After: commit 3b3b6468a1 (the fix). The tests of the reported surface workflows were added on top as c35166ca9c.

## Stack of a job with the 512 kB default of macOS

The test "JobManager job has a stack of at least 4 MB" sets the default stack size of new threads to 512 kB, which is what a secondary thread gets on macOS. It does this with `pthread_setattr_default_np` (glibc). It then reads the stack size of a job thread.

| | Before | After |
|---|---|---|
| Stack of the job thread | 524288 bytes (512 kB), FAILED | at least 4 MB, passed |

- `before-slic3r-platform-tests.txt`: `slic3r-platform-tests "[JobManager]"` before the fix.
- `after-slic3r-platform-tests.txt`: all platform tests after the fix (101 assertions in 21 test cases). This includes "Stack size of a job keeps a larger default of the platform": Linux keeps its 8 MB.
- `after-ctest.txt`: full ctest after the fix, 20/20 passed.

## Reported surface workflows (#118, #120)

New tests in `TextToolTests.cpp` run the reported workflows without the GUI:
- "Text modifier above a ring is updated while its projection is toggled" (#118): a ring of about 260 000 triangles, "Use surface" and "Per glyph" toggled.
- "Text on a cylinder is updated while its height and depth are edited" (#120): three heights times three depths.

Each workflow runs twice: with the default stack, and with the 512 kB default of macOS. Every update must finish without a job issue, with a text mesh and the requested projection. A text that misses the surface would report `no_surface`.

Result: both pass on master e508c22b29 (72 and 128 assertions) and after the fix (`after-slic3r-shared-tests-emboss.txt`, 211 assertions in the 4 `[Emboss]` cases). The surface cut of these workflows does not overflow even a 512 kB stack on Linux. The reported crashes on macOS are not reproduced, so #118 and #120 stay open with `needs-print-test`. The 4 MB stack restores the 2.x parity for every job.
