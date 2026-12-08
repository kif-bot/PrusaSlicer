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

## Review round 1

Head 303eeb0371, rebased on master 9aad4e85e6 (the merge result with the master
of the time, which changed CMake files of this PR). The round adds:

- 49b023b24d Thumbnails: Bound the memory of the image decoders and encoders
- 6a415d2d60 Lua: Collect garbage before a host function's reservation fails
- ab183313c6 Post-processors: Offset by the non-zero rule and charge native memory first
- 570dce2e61 Post-processors: Format the changed lines with clang-format
- 303eeb0371 Post-processors: Fix the build and the tests of the review fixes

Before: the defects are the review's measurements on head 0b488b6b45 (a PNG of
2.4 MiB with zTXt chunks peaked at 2419 MiB; a clockwise square grew smaller by
`geom.offset(p, 1)`; garbage made `image.new` abort under a limit it fit). The
new tests were not run on that head.

After (Release build of the head):

- `after-r1/ctest-head.txt`: the full ctest, 22 of 22 test executables passed
  (master now has 22).
- `after-r1/thumbnails-codec.txt`: `[ThumbnailCodec]`, 12 test cases and 1272
  assertions passed, among them the PNG with 300 zTXt chunks of 8 MiB decoded
  within the 1 MiB header budget, wrong ancillary checksums, image data longer
  than the header, palette transparency, and a JPG wider than 65500 pixels that
  throws instead of exiting.
- `after-r1/slic3r-biz-lua-limits.txt`: `slic3r-biz-lua-tests [limits]`, 25 test
  cases and 496 assertions passed, among them the reservation after garbage.
- `after-r1/slic3r-shared-PostProcessor.txt`: `"[PostProcessor]~[slicing]"`, 70
  test cases and 2611 assertions passed, among them the non-zero offsets, offset
  0, the range errors, the encoder charge and dropped images under a limit.
- `after-r1/slic3r-shared-PluginStore.txt`: `[PluginStore]`, 5 test cases and 98
  assertions passed.
- `after-r1/slic3r-shared-export-path.txt`: the export through a real
  `ProjectInteractor` ("An export runs the on_export entry points before it
  writes the file"), 1 test case and 41 assertions passed.
