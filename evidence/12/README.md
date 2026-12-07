# E12: Text tool crashes

Base: master b7a9c25f56. Head: branch `epic/12-text-tool`. Linux, Release build. Every `ASSERT` of the emboss code is enforced in release builds, so a failed one closes the application.

## Unit tests (`slic3r-shared-tests "[Emboss]"`, new file `TextToolTests.cpp`)

| Test | Base | Head |
|---|---|---|
| Clearing the glyph cache keeps the glyphs of a running text job (#118) | FAILED, `0 == 4`: the job's glyphs were removed while it used them | passed |
| Text using the surface is updated when no other part of the object has a surface (#119) | aborted at `EmbossJob.cpp:335 ASSERT(!sources.empty())` | passed |

- `before-slic3r-shared-tests-emboss.txt`: output on the base.
- `after-slic3r-shared-tests-emboss.txt`: output on the head.
- `after-ctest.txt`: full ctest on the head, 19/19 passed.

## Application under Xvfb

A 2.x project was built with a text part that uses the surface and has only a modifier beside it, then loaded into the base application. The text tool opened with all its settings disabled, because the project's font is a font file. That existing behaviour is #598. The text could not be edited, so the abort was not triggered through the GUI, and this case has no before/after screenshot. The unit test drives the same update path (`start_update_volume`) that the text tool calls when the text is edited.

## Issues

- #118: glyph cache race (fixed) and "use surface" without a surface (fixed). The race itself is timing-dependent. The test reproduces its effect deterministically, but the crash was not observed in the application, so the issue is labelled `needs-print-test`.
- #119: the abort reproduced on the base by the unit test, and fixed.
- #120 (macOS 2.8.1), #121 (macOS, modifier next to the text), #122 (macOS 2.9.6): no separate cause was found in 3.0. They are covered by the same two fixes when the crash happens during an edit. They cannot be checked on macOS here, so they are fixed by analysis and labelled `needs-print-test`.
