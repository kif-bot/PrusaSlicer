# #462 review round 1 (PR #506)

Head: `e34a6987a5`. Build environment: Ubuntu 26.04 container, GCC, Ninja.
Paths are shortened: `<src>` is the source tree, `<deps-old>` the dependency bundle
built before this PR, `<deps-new>` the bundle built from the `deps/` tree of this PR,
`<deps-first-revision>` a Lua built from the first revision of the patch.

| File | What it shows |
| --- | --- |
| `ctest-full.txt` | Full ctest of the head against the new bundle: 18/18 passed. |
| `slic3r-biz-lua-tests-apicheck.txt` | `slic3r-biz-lua-tests` against Lua 5.4.8 + the patch built with `-DLUA_USE_APICHECK`: 544 assertions in 43 test cases pass. |
| `old-head-new-tests.txt` | The new and changed tests run against the old head `2611fe34e7` (same API-check Lua), with the test files of the intermediate commit `64f33596e5`: 9 cases fail, abort or time out, covering blockers 1-4 and the should-fix items. The round-2 review ran the final test files of `e34a6987a5` there (one call adapted so that it compiles) and counted 10, the handler test included. |
| `configure-checks.txt` | The configure check of the fixed hash seed: rejects the old bundle and a Lua built from the first revision of the patch, accepts the new bundle, and re-runs when one build tree switches between bundles. |
