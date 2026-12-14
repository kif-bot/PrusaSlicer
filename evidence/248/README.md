# #248 SVG `<use>` / `<defs>` content is not imported

Branch `epic/27-248-svg-use`, head 8bb362e41d, on master 3eb457e631:
- 8bb362e41d `SVG: Draw the elements referenced by <use>`

The SVG documents are generated strings in the new
`src/slic3r-shared/test/Slic3r/Biz/Emboss/NSVGUtilsTests.cpp` (a 10 × 10 square or a group in
`<defs>`, drawn by `<use>`). No upstream attachment is used.

## Runs

One Release build tree.

"Before" is master 3eb457e631 with the new tests (they use no new API):
- `before/test-svg-tag.log`: `[SVG]`, 7 of 8 test cases fail, 8 of 28 assertions (exit 42). nanosvg
  draws no shape for an element referenced by `<use>` (0 shapes where 1 or 2 are expected).
  "SVG use of a missing element is ignored" passes on the base as well: it guards that such uses
  stay ignored. The self-reference section that also passes on the base guards termination.

"After" is the head 8bb362e41d:
- `after/test-svg-tag.log`: `[SVG]`, 8/8 test cases, 70 assertions.
- `after/test-emboss-tag.log`: all `[Emboss]` test cases of `slic3r-shared-tests`, 27/27, 456
  assertions.
- `after/test-emboss-libslic3r.log`: `test_emboss.cpp` of `libslic3r_tests` (SVG files through
  `nsvgParseFromFile()`), 13/13, 67 assertions.
- `after/test-svg-import-users.log`: the test files importing `.svg` files
  (`FileOpeningInteractorTests.cpp`, `ArchiveExtractionTests.cpp`, `ProjectSaveTests.cpp`), 39/39,
  417 assertions.
- `after/ctest-summary.log`: full ctest, 22/22 suites passed.

Logs: absolute paths made repo-relative, the build directory named `build`.
