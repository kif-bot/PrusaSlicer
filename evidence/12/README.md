# E12: Text tool crashes

Builds: Linux, Release.
- Before: commit 2391a863a5 "Text tool: Add tests of text updates during edits". This is master dc7f7dacea plus the new tests, and the cache clear is moved behind `TextPresetManager::clear_glyph_cache()` without a change of behaviour.
- After: head 6c90b8f188 of `epic/12-text-tool`.

Every `ASSERT` of the emboss code is enforced in release builds, so a failed one closes the application.

## Unit tests (`slic3r-shared-tests "[Emboss]"`, new file `TextToolTests.cpp`)

| Test | Before | After |
|---|---|---|
| Clearing the glyph cache keeps the glyphs of a running text job (#118) | FAILED, `0 == 4`: the job's glyphs were removed while it used them | passed |
| Text using the surface is updated when no other part of the object has a surface (#119) | aborted at `EmbossJob.cpp:335 ASSERT(!sources.empty())` | passed |

- `before-slic3r-shared-tests-emboss.txt`: output before the fixes (2391a863a5).
- `after-slic3r-shared-tests-emboss.txt`: output on the head (6c90b8f188).
- `after-ctest.txt`: full ctest on the head, 20/20 passed.

## Application under Xvfb

A 2.x project was built with a text part that uses the surface and has only a modifier beside it, then loaded into the base application. The text tool opened with all its settings disabled, because the project's font is a font file. That existing behaviour is #598. The text could not be edited, so the abort was not triggered through the GUI, and this case has no before/after screenshot. The unit test drives the same update path (`start_update_volume`) that the text tool calls when the text is edited.

## Issues

- #118 (fixed, `needs-print-test`): the glyph cache race and "use surface" without a surface are both fixed. The race depends on timing. The test reproduces its effect deterministically, but the crash was not observed in the application.
- #119 (stays open, `needs-print-test`): the abort for a text whose only other volumes are modifiers is reproduced by the unit test and fixed. The reported workflow edits a text modifier above a printable die and crashed inside CGAL corefinement (GMP). That path is not reproduced, and this change does not address it.
- #120 (stays open, `needs-print-test`): the report edits the height and depth of a text on a cylinder, which has a printable surface. Neither fix is shown to cover that path.
- #121 and #122 (stay open, `needs-print-test`): both crashed in GMP during the surface cut (CGAL corefinement) on macOS. Neither fix covers that path, and it cannot be reproduced on Linux.
- #605 (filed): in 3.0, job threads run with the default stack size, which is 512 KB on macOS. 2.x used 4 MB stacks for its workers because of CGAL. This is a risk for the corefinement crashes above, but not a proven cause: #122 also crashed in 2.9.6, which had 4 MB stacks.
