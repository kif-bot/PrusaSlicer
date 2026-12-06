# Evidence for #462 (E06.2: Lua sandbox limits and determinism for pipeline plugins)

No GUI is involved; the evidence is test and probe output.

## Before (base commit `833d999ef9`)

The pipeline profile does not exist on the base commit, so its tests cannot compile there
(`LuaEngine::PipelineOptions` is missing). `before/probe.cpp` uses only the existing API (the
default engine, which is what any plugin got before this change), linked against the base build:

- `before/probe-output.txt`: three Lua states alive at the same time, in two processes. The
  iteration order of the same table with string keys and the first `math.random` value differ in
  every state; `string.dump`, `collectgarbage('collect')`, `math.randomseed()` and `__gc`
  metatables are available; there is no `json` or `base64`.
- `before/endless-loop.txt`: `while true do pcall(function() while true do end end) end` never
  returns; the probe had to be killed by `timeout` (exit code 124). The engine has no deadline,
  cancellation or memory limit.

## After (PR head)

- `after/slic3r-biz-lua-tests.txt`: the new `slic3r-biz-lua-tests` suite with per-test durations
  (memory bombs, endless loops wrapped in `pcall`/`xpcall`, cancellation from another thread,
  sticky abort, hook-free table loops, guarded string functions, sandbox contents, deterministic
  `math.random` and string-key order across simultaneously alive states, `json`/`base64`).
  Every endless-loop case stops at its 100 ms deadline.
- `after/plugin-types-test.txt`: `project.plugin` and `print.print_mode` plugins still load and run
  with the default engine and keep the functions the pipeline profile restricts.
- `after/ctest-summary.txt`: full ctest run of the PR head, all 18 suites pass. An earlier run on
  a heavily loaded machine failed once in `slic3r-shared-tests` ("Background process dispatches
  wipe_tower_geometry once available", a 5 s wait in a test this PR does not touch); the suite
  passed when rerun, and so did the full run above.
- `after/configure-without-fixed-seed.txt`: configuring against a Lua without the fixed
  `luai_makeseed` (the dependency bundle before this change) stops with a clear error.
- `after/control-unpatched-lua-determinism.txt`: control run. The PR head built against the old
  Lua with the configure check bypassed (`-DSLIC3R_LUA_HAS_FIXED_SEED=1`): the string-key order
  test fails, so the fixed seed in `deps/+Lua` is what makes the order deterministic.
