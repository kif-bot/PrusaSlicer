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

## After

Each file names the commit it was produced at. `<deps-old>` is the dependency bundle built before
this PR, `<deps-new>` the bundle built from the `deps/` tree of this PR.

Head `c78eb63fb6` (owner decisions D18 and D19 implemented):

- `after/slic3r-biz-lua-tests.txt`: the `slic3r-biz-lua-tests` suite with per-test durations,
  49 test cases and 740 assertions (memory bombs ending as the sticky memory limit abort, endless loops wrapped in `pcall`/`xpcall`,
  cancellation from another thread, sticky abort, polls at the boundaries of `run_script()` and
  `run_file()`, hook-free table loops, guarded string functions and captures, formatting without
  addresses, sandbox contents, deterministic `math.random`, string-key order and `table.sort`,
  `json`/`base64` including `json.empty_array` and `json.as_array`). Every endless-loop case stops at its 100 ms deadline.
- `after/plugin-types-test.txt`: `project.plugin` and `print.print_mode` plugins still load and run
  with the default engine and keep the functions the pipeline profile restricts.
- `after/ctest-summary.txt`: full ctest run, all 18 suites pass.
- `after/configure-without-fixed-seed.txt`: configuring against `<deps-old>` stops with a clear
  error. The check links against the selected Lua library (code of `e34a6987a5`, unchanged since).

First head `2611fe34e7` (kept for reference; the configure check of that head looked for the
patched macro in the headers instead):

- `after/control-unpatched-lua-determinism.txt`: control run. That head built against the old Lua
  with the configure check bypassed (`-DSLIC3R_LUA_HAS_FIXED_SEED=1`): the string-key order test
  fails, so the fixed seed in `deps/+Lua` is what makes the order deterministic.

## Review rounds

- `review-r1/` (head `e34a6987a5`): configure checks of the linked marker, the suite against an
  API-checked Lua, the new tests against `2611fe34e7` (run with the test files of an intermediate
  commit, see its README), full ctest.
- `review-r2/` (head `e6b6f49d9d`): `table.sort` with the stock `ltablib.c` sort against the
  profile's sort, the suite against an API-checked Lua, full ctest.
- `review-r3/` (head `c78eb63fb6`, D18 and D19): the new tests against `e6b6f49d9d`, the suite
  against an API-checked Lua, full ctest.
