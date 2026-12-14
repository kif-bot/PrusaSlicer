# #244 round 2: empty SVG fill stays unhealed, stored flags tested

Branch `epic/27-244-emboss-unhealed`, head 23531029f0 (on cdd96b39ce, master 3eb457e631):
- 23531029f0 `Emboss: Keep an empty SVG fill unhealed, and test the stored flags`
  - `NSVGUtils.cpp`: the empty fill returns `{{}, false}`. With the new `is_healed = true`
    default, `return {};` would have reported the empty shape as healed; 2.9.7 returns false.
  - `3MFTests.cpp`: new test "3MF emboss shape stored as unhealed loads as unhealed", and a
    sixth row of the units test (both flags true loads as inches only).

## Runs

The Release build tree of round 1, rebuilt incrementally at 23531029f0. Green run only: the
round 1 runs (`../before`, `../after`) show the red state of the reading defects.

- `test-emboss-stored-unhealed.log`: the new test passes, 4 assertions.
- `test-source-units.log`: "3MF volume source reads the meters flag when the inch flag is false"
  passes, 120 assertions (six combinations).
- `test-3mf-tag.log`: all `[3mf]` test cases, 20/20, 419 assertions.
- `test-emboss-tag.log`: all `[Emboss]` test cases of `slic3r-shared-tests`, 21/21, 453
  assertions.
- `test-emboss-libslic3r.log`: `test_emboss.cpp` of `libslic3r_tests`, 13/13, 67 assertions.
- `ctest-summary.log`: full ctest, 22/22 suites passed.

Logs: absolute paths made repo-relative, the build directory named `build`.
