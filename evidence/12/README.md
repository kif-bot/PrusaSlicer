# E12: Text tool crashes

Builds: Linux, Release.
- Before: commit b101423c98 "Text tool: Add tests of text updates during edits". This is master dc7f7dacea plus the new tests, and the cache clear is moved behind `TextPresetManager::clear_glyph_cache()` without a change of behaviour.
- After: head 9e309cfb01 of `epic/12-text-tool`.

Every `ASSERT` of the emboss code is enforced in release builds, so a failed one closes the application.

## Unit tests (`slic3r-shared-tests "[Emboss]"`, new file `TextToolTests.cpp`)

| Test | Before | After |
|---|---|---|
| Clearing the glyph cache keeps the glyphs of a running text job | FAILED, `0 == 4`: the job's glyphs were removed while it used them | passed |
| Text using the surface is updated when no other part of the object has a surface | aborted at `EmbossJob.cpp:335 ASSERT(!sources.empty())` | passed |

- `before-slic3r-shared-tests-emboss.txt`: output before the fixes (b101423c98).
- `after-slic3r-shared-tests-emboss.txt`: output on the head (9e309cfb01).
- `after-without-disable-use-surface.txt`: the head with the `disable_use_surface()` call removed. The "no surface" test fails at the stored `use_surface`, so the test covers that line.
- `after-ctest.txt`: full ctest on the head, 20/20 passed.

## Application under Xvfb

A 2.x project was built with a text part that uses the surface and has only a modifier beside it, then loaded into the base application. The text tool opened with all its settings disabled, because the project's font is a font file. That existing behaviour is #598. The text could not be edited, so the abort was not triggered through the GUI, and this case has no before/after screenshot. The unit test drives the same update path (`start_update_volume`) that the text tool calls when the text is edited.

## Issues

- #118 (stays open, `needs-print-test`): the glyph cache race and "use surface" without a surface are fixed, and the tests show both. The reported project toggles "Use surface" and "Per glyph" on a text modifier above a printable ring. That update still runs the surface cut, which is not tested here, and the crash was also confirmed on a 3.0 alpha. So the issue stays open for a retest.
- #119 (stays open, `needs-print-test`): the abort for a text without a surface beside it (a modifier and a model part without triangles) is reproduced by the unit test and fixed. The reported workflow edits a text modifier above a printable die and crashed inside CGAL corefinement (GMP). That path is not reproduced, and this change does not address it.
- #120 (stays open, `needs-print-test`): the report edits the height and depth of a text on a cylinder, which has a printable surface. Neither fix is shown to cover that path.
- #121 (stays open, `needs-print-test`): a GMP crash on macOS after a text modifier was moved. The reported stack is truncated, so the caller is unconfirmed. The surface cut is plausible, because the drag can start a surface update.
- #122 (stays open, `needs-print-test`): a GMP crash inside CGAL corefinement during the surface cut on macOS. Neither fix covers that path, and it cannot be reproduced on Linux.
- #605 (filed): in 3.0, job threads run with the default stack size, which is 512 KB on macOS. 2.x used 4 MB stacks for its workers because of CGAL. This is a risk for the corefinement crashes above, but not a proven cause: #122 also crashed in 2.9.6, which had 4 MB stacks.
