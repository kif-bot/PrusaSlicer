# #586: SLA object request test sometimes sees the status still Running

Reproducer: the existing test "SLA object request slices the object until the step"
(`src/slic3r-shared/test/Slic3r/Biz/Slicing/SLAObjectRequestTests.cpp`), run in a loop under CPU
load. The loop script runs the test binary with the test name as the only filter, repeated N times,
while busy-loop processes keep every CPU of the allocation busy.

- `before/`: base master `f4235160ee`, 800 runs, 4 failures (`Running == Modified`, the failure
  reported in the issue).
- `after/`: PR head, 800 runs under the same load, no failure; full ctest passes.

Cause: the request completes when the SLA object reaches the main thread. The slicing thread sends
the object from inside `print->slice()` and sets the status back to `Modified` only after `slice()`
returns, so the main thread can handle the object first. The test now waits until the status events
leave `Running` before it checks that the slicing stopped in `Modified`.
