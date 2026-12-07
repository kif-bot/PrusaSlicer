# #113: crash on opening a 3MF (`ASSERT(is_convex(sh))` in `DecomposedShape`)

## Result
Not reproducible on master `3d56913680`. Fixed by upstream commit `e3660db498`
("Handle empty ArrangeItems and show a warning to the user", first released in 3.0.0-alpha13).

## Root cause (on 3.0.0-alpha11/alpha12)
`ArrangeItem::ArrangeItem` built the convex hull of the item outline and passed it to
`DecomposedShape(ConvexShape)`, which asserts `is_convex()`. For an empty outline (an object with
nothing above the bed, or one thinner than the simplification tolerance) the hull is an empty
polygon, and `is_convex()` returns false for fewer than three points. `ASSERT` is active in
release builds, so the application aborted. `e3660db498` returns early for an empty outline and
reports the item as not packed.

A non-empty outline cannot reach the assertion on master: `simplify()` ends with a union, so a
non-empty result has a positive area, its hull has at least three non-collinear points, and
`is_convex()` holds.

## Reproducer
`E10EmptyItemTests.cpp` (in this directory) builds an `ArrangeItem` from an empty outline with the
3 mm offset the desktop arrange uses, and from a sliver thinner than the tolerance.

- `before/arrange-test-alpha12.txt`: tag `version_3.0.0-alpha12`. The first test aborts with the
  message of the report: `Assertion failed at ArrangeItem.cpp:34 ... ASSERT(is_convex(sh))`.
- `after/arrange-test-master.txt`: master `3d56913680`, both tests pass.
- `after/master-load.png` and `after/master-load-dialogs.json`: the desktop application on master
  opens the 3MF attached to the report (5 objects, no configuration). It loads without a crash.
  The dialogs were answered with the defaults ("No" to the multi-part question, "OK"). Three of
  the five objects end up in "Out of bed"; that placement is not part of this crash and is filed
  separately.

What did not work: the 3.0.0-alpha12 desktop application stops at a wxWidgets GL attribute
assertion in the headless test environment before it loads a file, and the alpha12 CLI arrange of
the same 3MF does not crash, because it does not use the outline that the desktop load uses. The
link between the attached file and the empty outline is therefore not confirmed by a run.
