# #123: hollowing crashes (`prusa3d/PrusaSlicer#16243`)

Fixed by the commit "Fix #16243: SLA: Hollowing crashes on a mesh with unreferenced vertices"
(PR: see the issue comment).

## Reproducer

1. CLI, SL1S SPEED, `0.05 Normal @SL1S`, `--hollowing-enable`, with the project attached to the
   upstream report. The file is not stored here because its licence is unknown.
   - before (PR base `b7a9c25f569d238c44d0737c726dd26ec70a1978`): SIGSEGV after 2 s, see `before/cli.txt`. The stack is
     in CGAL `volume_connected_components`, called from the preview of the hollowing step.
   - after (PR head `377693728db7c12dfbb6ca3614a70aafccad19af`): the archive is written. With hollowing it uses 9.80 ml of resin, and 12.82 ml
     without (`after/cli.txt`).
2. Unit tests added by the PR, run on the PR base with only the tests added, and on the PR head:
   - `slic3r-biz-cgal-algorithms-tests [MeshBoolean]`: a cube with unreferenced vertices.
   - `sla_print_tests [Hollowing]`: SLAPrint slices such a cube with hollowing.
   - before: the volume case of `[MeshBoolean]` and `[Hollowing]` crash with SIGSEGV. The difference
     case of `[MeshBoolean]` passes on the base too, as the difference does not run the volume check
     (`before/unit-tests.txt`). after: all pass (`after/unit-tests.txt`).

## Root cause

The project's mesh contains 9 vertices that no triangle references. The conversion into a CGAL
`Surface_mesh` kept them as isolated vertices without a halfedge, and `does_bound_a_volume()`
dereferenced that halfedge.

![before](before/cli.png)
![after](after/cli.png)
