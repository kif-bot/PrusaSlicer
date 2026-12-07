# #442: SL1SVG layers fill holes and are invisible in viewers (`prusa3d/PrusaSlicer#14618`)

Fixed by the commit "Fix #14618: SLA: SL1SVG layers fill holes and are invisible in viewers"
(PR: see the issue comment).

Revisions:
- before: base `afbbc9faa5252ccfe3dad093641f729c72973958`. The unit test run adds only the test of the PR.
- after: PR head `cfe54c2204182143d28ea318d4737148e4d12d87`.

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
   - after: passes; all 46 SLA test cases pass (`after/unit-tests.txt`).

![before](before/render.png)
![after](after/render.png)
