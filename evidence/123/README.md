# #123: hollowing crashes (`prusa3d/PrusaSlicer#16243`)

Fixed by the commit "Fix #16243: SLA: Hollowing crashes on a mesh with unreferenced vertices"
(PR: see the issue comment).

## Reproducer

1. CLI, SL1S SPEED, `0.05 Normal @SL1S`, `--hollowing-enable`, with the project attached to the
   upstream report. The file is not stored here because its licence is unknown.
   - before (master `314066ee11`): SIGSEGV after a few seconds, see `before/cli.txt`. The stack is
     in CGAL `volume_connected_components`, called from the preview of the hollowing step.
   - after (PR head): the archive is written. With hollowing it uses 9.80 ml of resin, and 12.82 ml
     without (`after/cli.txt`).
2. Unit tests added by the PR, run on master with only the tests added, and on the PR head:
   - `slic3r-biz-cgal-algorithms-tests [MeshBoolean]`: a cube with unreferenced vertices.
   - `sla_print_tests [Hollowing]`: SLAPrint slices such a cube with hollowing.
   - before: both crash with SIGSEGV (`before/unit-tests.txt`). after: both pass (`after/unit-tests.txt`).

## Root cause

The project's mesh contains 9 vertices that no triangle references. The conversion into a CGAL
`Surface_mesh` kept them as isolated vertices without a halfedge, and `does_bound_a_volume()`
dereferenced that halfedge.

![before](before/cli.png)
![after](after/cli.png)
