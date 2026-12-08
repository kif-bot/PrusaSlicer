# #570 Lua geom, image, on_export and the plugin store: evidence

Branch `epic/570-lua-geom-image-export`, head 0b488b6b45, on master 64cbd91744:

- 7eae03e36f Lua: Let host functions reserve memory and check their output size
- b502ca0a7b Thumbnails: Decode PNG, JPG and QOI images within limits
- 0b488b6b45 Post-processors: Add geom, image, on_export and the plugin store

## Before

`before/compile-errors.txt`: the new and changed test files and their CMake
entries, built on master 5119c68ae8 (the base when the work started). They do not
compile:

- `GCodePostProcessorExportTests.cpp` and `PluginStoreTests.cpp`: there is no
  `PluginStore.hpp` (no per-bundle store, no `on_export`);
- `test_thumbnail_codec.cpp`: there is no `ThumbnailCodec.hpp` (no decoder);
- `PipelineSandboxTests.cpp`: `LuaEngine` has no `reserve_memory` and no
  `check_output_size`.

`GCodePostProcessorModulesTests.cpp` (the `geom` and `image` modules) and the
changed `GCodePostProcessorTests.cpp` compile on master but were not run there:
that needs a full build of the base, and on master the globals `geom` and
`image` are nil, so every test of the modules fails at its first call.

## After

Built and tested on the head rebased on master 64cbd91744 (Release). A later
amend changed only a comment in `GCodePostProcessorModules.hpp`.

- `after/ctest-head.txt`: the full ctest, 20 of 20 test executables passed.
- `after/slic3r-shared-PostProcessor.txt`: `slic3r-shared-tests
  "[PostProcessor]~[slicing]"`, 66 test cases and 2471 assertions passed. These
  include `on_export` (renaming, warnings, failures, abort and its limits),
  `ctx.store`, the `geom` and `image` modules and malformed input.
- `after/slic3r-shared-PluginStore.txt`: `[PluginStore]`, 5 test cases and 98
  assertions passed (paths stay in the store directory, commit and rollback,
  quota, unreadable files are never overwritten, locking and cancellation).
- `after/thumbnails-codec.txt`: `thumbnails_tests [ThumbnailCodec]`, 7 test
  cases and 1241 assertions passed (round trips, truncated and corrupt PNG, JPG
  and QOI data, the size checked before the pixels are allocated).
- `after/slic3r-biz-lua-limits.txt`: `slic3r-biz-lua-tests "Host functions*"`,
  2 test cases and 11 assertions passed (memory reservation and the output
  limit).

Compiler command lines are removed from the logs and the dependency prefix is
shortened to `<deps>`.
