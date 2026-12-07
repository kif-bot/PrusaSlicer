# #442: SL1SVG layers fill holes and are invisible in viewers (`prusa3d/PrusaSlicer#14618`)

Fixed by the commit "Fix #14618: SLA: SL1SVG layers fill holes and are invisible in viewers"
(PR: see the issue comment).

Revisions:
- before: base `afbbc9faa5252ccfe3dad093641f729c72973958`. The unit test run adds only the test of the PR.
- after: PR head `3d5d1aa44a0b9eb284c936659bf095adab8dc767`.

## Reproducer

1. CLI SL1SVG export of `tests/data/cube_with_hole.obj` on SL1S SPEED (`before/cli.txt`,
   `after/cli.txt`, layer 150 in `layer.svg`), rendered by headless Chrome on a white and on a
   grey page (`render.png`):
   - before: the contour and the hole are two separate `<path>` elements, both filled white, with
     no background. On a white page nothing is visible; on a grey page the slice is a solid square,
     the hole is filled.
   - after: one `<path>` with the contour and the hole as subpaths, `fill-rule: evenodd`, and a
     black CSS background on the root element. The slice is a white ring on black.
2. New unit test `SL1SVG layer cuts out holes and has a black background` in `sla_print_tests`:
   it renders a layer with a square hole with nanosvg and checks that the hole is empty and the ring
   filled.
   - before: fails on the background and on the filled hole (`before/unit-tests.txt`).
   - after: passes; all 47 SLA test cases pass (`after/unit-tests.txt`).
3. Review round 1: a small self-intersecting hole, which simplification repairs into a ring that
   collapses on the 0.1 mm grid, was written as `l` without coordinates. Viewers stop a path at
   such an error, so with all holes in one path the following holes stayed filled. Test
   `SL1SVG layer skips a hole which collapses on the output grid`: fails with the writer of round 1
   (`before/collapsed-hole-round1.txt`), passes at the head. Collapsed rings are skipped.

![before](before/render.png)
![after](after/render.png)
