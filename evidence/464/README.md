# Evidence for #464 (E06.4a: Lua gcode.post_processor runner and API)

No GUI is involved. The evidence is test output and a comparison of the G-code corpus.

The head is `dbd8074228`, on base `10fe2e8e5f`. Its commits:

- `f4d9e5388c` libpgcode: Add a modal state scanner of the G-code
- `0c4dc851bb` Lua: Run a script with a chunk name
- `882f8e0260` Domain: Add the script of a post-processor to the plan entry
- `53f8de2b2d` GCode: Give the post-processors the placeholder parser of the plate
- `be0f5dada9` Lua: Load gcode.post_processor plugins with a snapshot of their bundle
- `0920d79b08` Slicing: Resolve the post-processing plans again when the plugins change
- `dbd8074228` Lua: Run the gcode.post_processor plugins of a plate

## Before (base `10fe2e8e5f`)

`before/compile-errors.txt` comes from copying the new and changed test files of this PR onto the base, together with the `test/data/post-processors` plugins and the test list entries, then building only the four test objects. None of them compile, because the API under test does not exist on the base:

- `ModalState.hpp` is missing for `ModalStateTests.cpp`.
- `GCodePostProcessorRunner.hpp` is missing for `GCodePostProcessorTests.cpp`, `PostProcessTests.cpp` and `test_line_context.cpp`.

## After (head `dbd8074228`)

- `after/slic3r-shared-PostProcessor.txt`: `slic3r-shared-tests "[PostProcessor]"`, 23 test cases and 989 assertions, with the list of the cases and every assertion. Runner and API tests:
  - real plugins from `test/data/post-processors`, loaded through the plugin registry and the production resolver;
  - plan errors and warnings: not installed, an API 2 bundle not loaded, an invalid entry at its index, the printer condition, another major version, the parameters, the order of the errors;
  - identity with the contexts;
  - edits, written lines and context inheritance;
  - a chain of three entries;
  - the bundle changed on disk during a run, which does not change the executed code;
  - `ctx.fail()` (also inside `pcall`) and Lua errors with their `file.lua:line`;
  - errors of the API;
  - the time limit (also inside `pcall`), the memory and output limits, cancel;
  - determinism of `math.random`;
  - warnings deduplicated and limited to 20 per run;
  - every member of `gcode`, `Line`, `ctx.output` and `ctx`;
  - `ctx.render()` with the frozen timestamp;
  - thumbnail sizes;
  - the pause and color change blocks.

  End-to-end tests through the slicing interactor with the production resolver and runner:
  - a plugin pause appears in `custom_gcode_per_print_z`;
  - a failing plugin fails the plate at its entry (`entry 2 of printer_post_processors`, `failing.lua:13`);
  - inherited preset entries with an invalid one fail the plate at index 1 (D20, `entry 2 of print_post_processors`), and the valid inherited one runs;
  - plans are resolved again after a plugin is installed or its bundle changes, but not after a rescan without a change.
- `after/fff-lua-identity-corpus.txt`: `fff_print_tests` with a Lua post-processor that keeps every line, run on the 12 corpus jobs. The G-code is byte-identical to the export without a plan, the line contexts are kept, and there is no post-processor warning.
- `after/corpus-lua-identity-sha256.txt`: per corpus job, the SHA-256 of the normalized G-code without a plan and with the Lua identity plan. All 12 are identical.
- `after/libpgcode-ModalState.txt`: `libpgcode-tests "[ModalState]"`, 4 test cases. They cover the words of a line, the modal state, the move kinds, and random access through the checkpoint index.
- `after/slic3r-shared-PostProcessHook.txt`: the existing `[PostProcessHook]` tests of the slicing interactor. They now use the inherited entry of an installed test plugin.
- `after/ctest-full.txt`: full ctest at the head, 18 of 18 passed.
- `after/ctest-merge-master.txt`: full ctest on the merge of the head with master `81b7d05616`, which changes `ProjectInteractor` and the slic3r-shared `CMakeLists.txt`: 18 of 18 passed.
