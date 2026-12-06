# #462 review round 2 (PR #506)

Head: `e6b6f49d9d`. Build environment: Ubuntu 26.04 container, GCC, Ninja, the dependency bundle
built from the `deps/` tree of this PR. `<src>` is the source tree, `<build>` the build tree.

| File | What it shows |
| --- | --- |
| `table-sort-stock-vs-profile.txt` | The input of the equal-elements test sorted by the stock Lua 5.4.8 interpreter: a different order in each of three runs one second apart. The test built with the profile keeping the stock `table.sort` (the two lines of `Sandbox::install()` that replace it removed): it fails in each of three runs, and two engines in one process already differ. With the profile's own sort it passes in each run. |
| `slic3r-biz-lua-tests-apicheck.txt` | `slic3r-biz-lua-tests` against Lua 5.4.8 + the patch built with `-DLUA_USE_APICHECK`: 603 assertions in 46 test cases pass. |
| `ctest-full.txt` | Full ctest: 18/18 suites pass. |
