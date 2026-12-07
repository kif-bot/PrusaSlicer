# Evidence for #464 (E06.4a: Lua gcode.post_processor runner and API)

No GUI is involved. The evidence is test output and a comparison of the G-code corpus.

The head is `7f1cc7748e`, a merge of master `9537b611d9` into `f16c260446`, on base `10fe2e8e5f`; the branch also includes master `dc7f7dacea` (merge `bc7972705e`). Its commits:

- `f4d9e5388c` libpgcode: Add a modal state scanner of the G-code
- `0c4dc851bb` Lua: Run a script with a chunk name
- `882f8e0260` Domain: Add the script of a post-processor to the plan entry
- `53f8de2b2d` GCode: Give the post-processors the placeholder parser of the plate
- `be0f5dada9` Lua: Load gcode.post_processor plugins with a snapshot of their bundle
- `0920d79b08` Slicing: Resolve the post-processing plans again when the plugins change
- `dbd8074228` Lua: Run the gcode.post_processor plugins of a plate

Round 1 of the review added:

- `68ab9a49da` libpgcode: Read the parameters with the grammar of the G-code reader
- `619167eddd` Crypto: Treat the end of a file as the end of its stream
- `76e04e28ad` Lua: Keep Lua errors out of the C++ frames of host functions
- `dfaf9b99e1` Slicing: Resolve the plans of all open projects and plate positions
- `3072b88543` Lua: Harden the post-processor API and discover from the snapshot

Round 2 added:

- `af7b38f90f` Lua: Discover the post-processors with the limits of the pipeline
- `713a92f8a6` Slicing: Test bed undo and plugin changes through the project interactor

Round 2 of the review added:

- `bd1da35ba4` libpgcode: Keep a bare parameter apart from the word after it
- `913b47ffd7` Lua: Count each layer change in the layer statistics
- `fef45b64ad` Lua: Poll the limits after the final work of a post-processor run
- `d50712d4cf` Lua: Document the read-only views of the post-processor API
- `3d354a7a42` Crypto: Reject a stream without a buffer
- `ced8ad9fb8` Lua: Keep the bundles that fail at discovery and bound the discovery

Round 3 of the review added:

- `484570faa2` Lua: Fall back to the old discovery only after a clean limited run

Round 4 of the review added:

- `eff77a85f4` Lua: Run each script of a post-processor bundle exactly once

Round 5 of the review added:

- `a80322ff8b` Lua: Allow only post-processors in a bundle with post-processors

Round 6 of the review added:

- `c5be66d6e0` Lua: Run a failed module once, check the metadata types, list a bundle once

Then master `dc7f7dacea` was merged into the branch:

- `bc7972705e` Merge master into epic/464-lua-runner (the only conflict is in the test list of the slic3r-shared `CMakeLists.txt`: both sides add a test file and both are kept; the tree is the same as that of the merge `175e52d115` tested below)

Round 7 of the review added:

- `764be87370` Lua: Decide what can be uninstalled with one rule

Round 8 of the review added:

- `7ccd3bb8cf` Lua: Require the fields of a post-processor and check thumbnail sizes

Round 9 of the review added:

- `6ae2f3ec67` Lua: Check the required fields of post-processors only

Round 10 of the review added:

- `f16c260446` Lua: Drop a post-processor of a bundle without its API unread
- `7f1cc7748e` Merge master into epic/464-lua-runner (master `9537b611d9`, no conflicts)

## Before (base `10fe2e8e5f`)

`before/compile-errors.txt` comes from copying the new and changed test files of this PR onto the base, together with the `test/data/post-processors` plugins and the test list entries, then building only the four test objects. None of them compile, because the API under test does not exist on the base:

- `ModalState.hpp` is missing for `ModalStateTests.cpp`.
- `GCodePostProcessorRunner.hpp` is missing for `GCodePostProcessorTests.cpp`, `PostProcessTests.cpp` and `test_line_context.cpp`.

## After (head `7f1cc7748e`)

- `after/slic3r-shared-PostProcessor.txt`: `slic3r-shared-tests "[PostProcessor]"`, 53 test cases and 1720 assertions, with the list of the cases and every assertion (`-s`). Runner and API tests:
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
  - the pause and color change blocks;
  - since round 1:
    - `ctx.plate.index`, the 1-based plate position, and `ctx.plate.id`, the bed instance id;
    - `ctx.stats` from the chain input;
    - the header counting toward the output limit;
    - read-only context and object views;
    - raw reads of the plugin's tables;
    - the G-code reader grammar (`X 20`);
    - the E modes of the analyser;
    - one object per layer range in a sequential print;
    - the nearest Lua frame and file names with spaces in error locations;
    - cancellation during a native call;
    - discovery with a top-level `require`;
    - discovery with limits: an endless top-level loop and a memory bomb fail their bundle with the time and the memory limit, looping metamethods of `info` and of the globals are not run, and the scan goes on;
    - an empty member of a bundle;
  - since round 2 of the review:
    - bare axis words kept apart by `line:with` (`G28 X Y` without X gives `G28 Y`), with G28 and G92 cases;
    - layer count, heights and times that agree for sequential objects;
    - the `type()` of `ctx`, `ctx.objects` (tables) and of the read-only views (userdata, D24);
    - the `gcode` module at discovery, in a required module and at the top level;
    - bundles that fail at discovery listed with their reason (time limit, memory limit, metadata over 4096 values), ignored by the resolver, and uninstallable;
    - a bundle with post-processors whose snapshot fails, without discovery from the disk;
    - a bundle with post-processors and project plugins: the project plugins keep their discovery, a post-processor must pass the limited one;
  - since round 3 of the review:
    - any failure of the limited discovery fails the bundle and no script runs again without the limits: the string-size guard, a Lua error, a syntax error, the seeding guard and an API error, each followed by a project plugin that must not be loaded;
    - the fallback to the discovery of the project plugins only after a clean limited run, including a project plugin whose `info` inherits its fields and a module; a post-processor declared only through a metatable is not loaded;
    - an exception while the files of a bundle are listed, and bundles with a directory that cannot be traversed, listed as failed;
    - a failed copy of a bundle that does not hide a healthy copy with the same id and version;
  - since round 4 of the review:
    - each script of a bundle with post-processors runs once, under the limits; the plugins of every type come from that run: a project plugin and a post-processor with inherited `info` fields, a module that is no plugin, an `__index` function that is never called, and a project plugin that catches the size-guard refusal with `pcall` (its entry is the one of the limited run);
    - uninstall removes the healthy user copy, not a failed bundled copy with the same id and version, and a bundled copy alone cannot be uninstalled.
  - since round 5 of the review (D25; it replaces the mixed bundles of rounds 2 to 4):
    - a bundle with post-processors contains only post-processors: a project plugin, a project type inherited from an `__index` table, a print mode, a missing `process()`, a table `condition`, a top-level script that declares nothing, an `info` with an `__index` function (never called) and an entry that requires another entry each fail their bundle with the reason; a valid bundle in the same scan loads a post-processor with an inherited type and one that catches the size-guard refusal (its entry comes from the only, limited run);
    - each file runs at most once: the entries are the top-level `.lua` files, the modules are in subdirectories; a module that needs its name (`...`), required under two names by one entry and by a second entry, runs once in each entry's engine and never as an entry; a post-processor in a subdirectory is never an entry;
    - a required module gets its name at discovery and in the run;
    - a user copy behind a healthy bundled copy with the same id and version is listed as shadowed, never run, and uninstalled; the plugin and the plan come from the bundled copy.
  - since round 6 of the review:
    - a module that fails runs once: required twice with `pcall`, it raises its error both times; a circular `require` raises `circular require of 'lib.a'` and the module runs once; both at discovery and in the run;
    - every metadata field is checked by type without conversion: twelve wrong types (an uncalled helper as `thumbnails`, a table `id`, a number `title`, a string `w`, a function in `allowed_values`, an inherited string `thumbnails`, and others) fail their bundle with the path of the field and the expected type; a bundle with every field valid loads;
    - the installed list has one record per bundle id and version, removable when a user copy exists.

  - since round 7 of the review:
    - uninstall and the installed list use one rule (`PluginRegistry::is_removable()`): a user copy extracted into a version-suffixed directory next to a bundled copy is listed as removable and uninstalled, the bundled copy is kept and then listed as not removable and refused; an unprotected copy outside the user installation root is listed as not removable and refused.
  - since round 8 of the review:
    - the fields the parser requires are checked with their path: a missing, empty or dotted `info.id`, a missing or non-function `process`, a missing or empty parameter `name` or `type` (also of the second parameter) each fail their bundle; each thumbnail width and height must be an integer from 1 to 999 (the range of the `thumbnails` config) before it is converted, so 32.5, 0, -32, 1000, 2147483648, `math.huge` and a missing height fail their bundle; sizes 1x999 and 300.0x300 load.
  - since round 9 of the review:
    - the same checks only apply to post-processors (`Plugin::parse_post_processor()`): a number as the id, a callable table as `process`, a labeled parameter with an empty name and 1024x768 thumbnails also fail a post-processor bundle, while the same entries of a project plugin or a print mode load and run as on the base (`after/slic3r-shared-plugin-types.txt`).
  - since round 10 of the review:
    - a post-processor in a bundle whose manifest does not require the API is dropped unread by `Plugin::parse()`, so a table as a parameter default, a number as `allowed_values`, a table as `menu` or a raising `__index` of `info` no longer abort the scan (`after/slic3r-shared-plugin-types.txt`); with the `Plugin.cpp` of round 9 that test aborts (SIGABRT).

  End-to-end tests through the slicing interactor with the production resolver and runner:
  - a plugin pause appears in `custom_gcode_per_print_z`;
  - a failing plugin fails the plate at its entry (`entry 2 of printer_post_processors`, `failing.lua:13`);
  - inherited preset entries with an invalid one fail the plate at index 1 (D20, `entry 2 of print_post_processors`), and the valid inherited one runs;
  - plans are resolved again after a plugin is installed or its bundle changes, but not after a rescan without a change;
  - the plans of every open project are resolved again, not only those of the selected one;
  - a sliced plate renumbered by the deletion of an earlier bed is post-processed again with its new position;
  - with the real project interactor and undo store, a plate is post-processed as plate 2, as plate 1 after bed 1 is deleted, as plate 2 after the undo and as plate 1 after the redo;
  - with two open projects, a plugin removed while project B is selected leaves project A's plate invalid, and project A cannot export its old result.
- `after/fff-lua-identity-corpus.txt`: `fff_print_tests` with a Lua post-processor that keeps every line, run on the 12 corpus jobs. The G-code is byte-identical to the export without a plan, the line contexts are kept, and there is no post-processor warning.
- `after/fff-lua-layer-statistics.txt`: `fff_print_tests` with a Lua post-processor that reports `ctx.stats.layer_count`, `#ctx.stats.layer_z` and `#ctx.stats.layer_times` on the 12 corpus jobs; the three agree on every job.
- `after/corpus-lua-identity-sha256.txt`: per corpus job, the SHA-256 of the normalized G-code without a plan and with the Lua identity plan. All 12 are identical. Since master `dc7f7dacea` is merged into the branch, every export has one more line, with and without the plan, so the hashes differ from rounds 1 to 6; at the head they are the same as in rounds 7 to 9.
- `after/libpgcode-ModalState.txt`: `libpgcode-tests "[ModalState]"`, 6 test cases and 398 assertions. They cover the words of a line, agreement with the parameters of `GCodeReader` (values and presence, bare axes of G28 and G92 included) and their text ranges, the modal state (including G90 keeping E relative after M83), the move kinds, and random access through the checkpoint index.
- `after/slic3r-shared-PostProcessHook.txt`: the existing `[PostProcessHook]` tests of the slicing interactor. They now use the inherited entry of an installed test plugin.
- `after/slic3r-biz-lua.txt`: `slic3r-biz-lua-tests`, 52 test cases and 754 assertions. They include the guarded host functions under the memory limit, errors raised from them, and text-only chunks.
- `after/slic3r-biz-crypto.txt`: `slic3r-biz-crypto-tests`, 6 test cases and 45 assertions. They include a file streamed whole at sizes around the buffer size, an empty file among them, an unreadable file, and a zero buffer size rejected before the file is opened.
- `after/slic3r-shared-plugin-types.txt`: `slic3r-shared-tests "[plugin][lua]"`, 3 test cases and 32 assertions, with every assertion (`-s`): the existing plugin types load and run with the default engine; the entries that the checks of post-processors would refuse (an id that ends with a dot, a labeled parameter with an empty name, a callable table as `execute`, a print mode with 1024x768 thumbnails) load and run as on the base, and with the `Plugin.cpp` of round 8 none of them loads; a post-processor in a bundle without its API is dropped unread, also with a table default, a number as `allowed_values`, a table menu or a raising `__index`, and the project plugin of that bundle loads. A number as the id is not tested: the legacy parser aborts on it in a Debug build, on the base as well (#644).
- `after/ctest-head-merged.txt`: build of the head `7f1cc7748e`, which merges master `9537b611d9`, in a new configuration, and full ctest, 20 of 20 passed; `[LineContext]` 8 cases and 39666 assertions, `[PostProcessor]` with `[PostProcessHook]` 57 cases and 1779 assertions. The head is the merge with the current master, so there is no separate merge run this round.
