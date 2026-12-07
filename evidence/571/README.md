# #571: the canceled PresetUpdater install test depends on a 100 ms sleep

Reproducer: the existing test "PresetUpdater leaves no staged download behind when an install is
canceled" (`src/slic3r-shared/test/Slic3r/Biz/PresetUpdater/PresetUpdaterActionTests.cpp`), run in a
loop under CPU load (busy-loop processes on every CPU of the allocation).

- `before/`: base master `f4235160ee`, 200 runs, 2 failures (`manifest_seen` false, the failure in
  the issue).
- `after/loop-summary.txt`: PR head `f4b04e0a6f` (after review round 1), 400 runs of the test
  and 100 runs of the other 113 `[preset_updater]` test cases, no failure; full ctest passes.
- `after/loop-summary-r1.txt`: the same runs on the first head `225d06d881`.

Cause: `fx.wait()` returns as soon as the sync job has delivered its result, while that job is still
ending, so the install is queued behind it. A queued job starts only after the main thread has
handled the end of the previous one. The test slept on the main thread, so under load the cancel
dropped the install before it had started. The test now holds the worker inside the manifest
request with a gate, waits for it while it keeps dispatching on the main thread, then cancels.

A first version of the fix that waited for the gate without dispatching failed once in 200 runs
(the install never started within 20 s), which is how the real cause was found.
