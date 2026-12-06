# #462 owner decisions D18 and D19 (PR #506)

Head: `c78eb63fb6`. Build environment: Ubuntu 26.04 container, GCC, Ninja, the dependency bundle
built from the `deps/` tree of this PR. `<src>` is the source tree, `<build>` the build tree.

| File | What it shows |
| --- | --- |
| `prev-head-new-tests.txt` | The test files of the head run one case at a time against the previous head `e6b6f49d9d`. 7 of 49 cases fail or time out there: the memory limit cases (a `pcall` around a bomb continues, a `pcall` loop never ends) and the empty-array cases (`[]` decodes and encodes back as `{}`, no `json.empty_array` or `json.as_array`). |
| `slic3r-biz-lua-tests-apicheck.txt` | `slic3r-biz-lua-tests` against Lua 5.4.8 + the patch built with `-DLUA_USE_APICHECK`: 740 assertions in 49 test cases pass. |
| `ctest-full.txt` | Full ctest: 18/18 suites pass. |
