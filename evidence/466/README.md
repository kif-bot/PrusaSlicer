# Evidence for #466: CLI support for G-code post-processors, removal of post_process (E06.6)

Also covers #91 (binary G-code: the post-processors run on the ASCII G-code before it is
binarised) and #93 (the CLI asked about post-processing scripts that never ran).

Base: fork master f8926ab4f7 for the "before" runs. Head: the PR branch rebased on master
6602255a79 (2cab017c8d). Release build, Linux.

| File | Content |
|---|---|
| `before-build-errors.txt` | Base with only the new and changed tests copied in: the compiler errors of the test targets. `set_tag_contexts`, `find_file_sections`, `RemovedConfigOptions.hpp`, `CLIPostProcessing.hpp`, the new launcher options (`plugin_dirs`, the four limits), `PluginPostProcessActionParams` and `plugin init --type` do not exist. |
| `before-preset-test.txt` | Base: the preset test "Preset Evaluator ignores the removed post_process of a profile" fails (5 of 18 assertions). `post_process` is kept as a print setting of the three profile sets, with an error "Type mismatched for item post_process", and the removal is not logged. |
| `before-ctest-base.txt` | Base without the overlay: full ctest, 22/22 suites pass. |
| `after-ctest.txt` | Head (the merge result): full ctest, 22/22 suites pass. |
| `after-post-processor-tests.txt` | Head: the `[post_processor]` CLI end-to-end tests, the launcher tests of the new options and the preset test, by test case. 18 CLI cases (228 assertions), 4 launcher cases, the preset case, 10 `[PostProcessorEntry]` domain cases and 42 `[LineContext]` libpgcode cases. All pass. |
| `after-e2e-demo.txt` | Head: the launcher run by hand with the test bundle of the CLI tests (`e2e-demo.sh`): ASCII and binary slicing with a post-processor, a rename by `on_export()`, `plugin post-process` on the binary result, a failing, warning and missing post-processor, and a 2.9.7 INI with a `post_process` script, which slices without a prompt and reports that the script is not imported. |
| `e2e-demo.sh` | The script of `after-e2e-demo.txt`, run in the source directory with the build in `build-prusaslicer3-u26`. |

Note on `before-preset-test.txt`: on the base, the last check of that run was
`lines.find("Invalid key") == npos`. The test profiles also log other invalid keys, so the head
checks `"Invalid key post_process"` instead. The base does not log `Invalid key post_process`, so
with the final check that assertion would pass on the base. The other four failures remain:
`post_process` is kept and the removal is not logged.

Paths are shortened to `<src>`, `<tmp>` and `<deps>`.

## Round 2 (review fixes)

Head a2048f803c, rebased on master 0f0072fd7f. Release build, Linux.

| File | Content |
|---|---|
| `after-r2-ctest.txt` | Full ctest of the new head: 22/22 suites pass. |
| `after-r2-post-processor-tests.txt` | The same targeted runs as above. Now 19 CLI `[post_processor]` cases with 240 assertions, including the new "CLI warns that a bundle given by --plugin-dir replaces an installed copy" (an installed copy at 2.0.0 and at 0.5.0). All pass. |
| `after-r2-empty-input.txt` | `plugin post-process` on an empty file: a clear error, exit code 1, no output. Round 1 failed with an internal LineView error. |

Before the fix, round 1 printed no warning for an installed copy that a `--plugin-dir` bundle replaces. The reviewer checked this by hand on the round 1 head (review of PR #821, finding S1).
