# #533: intermittent SIGSEGV in "PresetUpdater stage updates"

- `before/stage-*`: the test crashed in 2 of 200 runs under CPU load on base master `f4235160ee`,
  with the same report as the issue (SIGSEGV after the `GENERATE` line).
- `before/asan-excerpt.txt`: the same loop under AddressSanitizer shows a heap use after free. A job
  result callback runs in a second `close()` of the dispatcher after the `JobManager` was destroyed.
- `before/unit-test.txt`: the new dispatcher test fails on the base dispatcher in 10 of 10 runs.
- `after/summary.txt`: on the PR head the dispatcher tests pass 10 of 10 and the stage test passes
  200 of 200 runs under the same load.

Cause: `StdMainThreadDispatcher::dispatch_on_main_thread()` checked the closed flag before it took the
queue lock. A worker thread could pass the check, `close()` could then set the flag and drain the
queue, and the worker then queued its function after the drain. A later `dispatch_enqueued()` or
`close()` ran it after the objects it refers to were gone. The flag is now checked under the queue
lock, and `close()` sets it under both queue locks.
