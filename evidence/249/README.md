# #249 + #250 step 1: STEP faces that are not triangulated (measuring only, no fix)

Base: master `3eb457e631` (the OCCT wrapper is unchanged on the measured branches). OCCT 7.6.1 from the project's dependencies, Linux build container.

**Inputs.** STEP files attached to the public upstream issues: the hinge of `prusa3d/PrusaSlicer#8998` (#249, "Towel Paper Holder v64.step") and a second file from a comment on that issue ("C_DrivenPlate_Free_print_broken.step"); the SolidWorks file of `prusa3d/PrusaSlicer#11042` (#250, "IKEA Ivar E3D Revo Nozzle block.STEP") and its re-export from a comment ("…_Default.STEP"). **The files are not in this repository (no licence).** The "owl" from Printables (mentioned on #249) was not measured: it is not attached to the issue.

## Harness
- `harness/measure_step.cpp`: a standalone program linked against the same OCCT libraries as `OCCTWrapper`. It reads each file as `OCCTWrapper.cpp` does (`STEPCAFControl_Reader`, the same solid traversal and transform), meshes each solid with `BRepMesh_IncrementalMesh`, and counts per solid:
  - faces with a null triangulation (the faces `OCCTWrapper.cpp:145` skips);
  - open edges and inconsistently oriented edges of the resulting mesh (vertices matched by exact coordinates, as admesh does);
  - for each failed face: surface type, area, UV bounds, edges, tolerances, `BRepCheck`, `ShapeAnalysis_Wire` checks, and whether a retry of that face alone recovers it.
  - Variants: as today; `ShapeFix_Shape`; retry of failed faces (0.001 mm/0.1 rad absolute, 0.01 and 0.1 relative); `ShapeFix_Shape` + retry; mesher without surface-deflection control / without internal vertices; `ShapeFix_Face` per face; `ShapeFix_Shape` with the wire self-intersection fixes and precision 1e-6; tolerances limited to 1e-4 + `ShapeFix_Shape`; pcurves projected again + `ShapeFix_Shape`; `ShapeFix_Shape` + `ShapeFix_Wireframe`; `ShapeFix_Shape` + `ShapeUpgrade_UnifySameDomain`.
  - Two parameter sets: the wrapper default (0.005 mm, 1 rad) and the GUI "Medium" import quality (0.003 mm, 0.5 rad).
- `harness/measure_ocp.py`: the same meshing with newer OCCT releases (the public `cadquery-ocp` wheels 7.6.3, 7.7.2, 7.8.1, 7.9.3, 8.0.1), plain STEP reader.
- `harness/run-*.sh`: the job scripts. `logs/info-*.txt`: the application itself, `--info` on each file (the end-to-end result after loading and mesh repair).

## Results (OCCT 7.6.1 of the project)
| file | solids / faces | failed faces, default (0.005 mm, 1 rad) | failed, GUI medium (0.003, 0.5) | open edges | application `--info` |
|---|---|---|---|---|---|
| #249 hinge v64 | 1 / 110 | 0 | 0 | 0 | manifold, 4 parts |
| #249 comment, driven plate | 1 / 167 | 0 | 0 | 0 | manifold |
| #250 nozzle block (SolidWorks) | 1 / 368 | **4** (cylinders) | **3** | **1790** (2275) | **not manifold, 1790 open edges**; volume 131080 vs 131795 of the STL the reporter attached |
| #250 comment, nozzle block re-export | 1 / 355 | 0 | 0 | 0 | manifold |

The 4 failed faces of the nozzle block (`logs/250-nozzle-block.txt`, DIAGNOSIS): cylindrical patches of 24–29 mm², one wire of 5–6 edges each, edge tolerance 0.244 mm (the file's own), `BRepCheck` valid, but `ShapeAnalysis_Wire::CheckSelfIntersection` reports the wire as self-intersecting in UV. BRepMesh gives no triangulation for them.

Healing and retry on the nozzle block (default parameters; GUI medium in the logs):
| variant | failed faces | open edges |
|---|---|---|
| as today | 4 | 1790 |
| `ShapeFix_Shape` | 4 | 1790 |
| `ShapeFix_Face` per face | 4 | 1790 |
| `ShapeFix_Shape` with wire self-intersection fixes, precision 1e-6 | 4 | 1790 |
| tolerances limited + `ShapeFix_Shape` | 4 | 2170 |
| pcurves projected again + `ShapeFix_Shape` | 4 | 1790 |
| `ShapeFix_Shape` + `ShapeFix_Wireframe` | 4 | 1790 |
| `ShapeFix_Shape` + `ShapeUpgrade_UnifySameDomain` | did not end in 300 s | – |
| mesher without surface-deflection control / internal vertices | 4 | 1790 |
| retry of failed faces | 3 (1 recovered) | **1899** (more: the face meshed alone does not share the edge points of its neighbours) |
| `ShapeFix_Shape` + retry | 3 | 1899 |

With the GUI medium parameters 3 faces fail, and no variant recovers any of them.

## Newer OCCT (`logs/occt-wheels.txt`)
| file | failed faces / open edges, OCCT 7.6.3, 7.7.2, 7.8.1, 7.9.3, 8.0.1 (all the same) |
|---|---|
| #250 nozzle block | 4 / 1790 |
| #249 hinge v64 | **1 / 127** (the 127 open edges of the upstream report) |
| #249 comment, driven plate | **2 / 314** |
| #250 re-export | 0 / 0 |

The same plain reader on the project's OCCT 7.6.1 (`logs/*-plain.txt`) gives 0 failed faces for the hinge and the driven plate, so the difference is the OCCT build, not the reading path. `ShapeFix_Shape` and a copy of the geometry (as the wrapper's transform) change nothing in the wheels either.

## Conclusion
- Of the four upstream files, only the #250 SolidWorks file still loses faces in 3.0: 4 of 368 faces, 1790 open edges, confirmed by the application. #249's hinge loads closed with the project's OCCT 7.6.1.
- Shape healing (ShapeFix in all tried forms) recovers none of the 4 faces. A retry of the failed faces recovers 1 of 4 with the default parameters and none with the GUI medium ones, and the recovered face does not match the edges of its neighbours, so it adds open edges.
- An OCCT upgrade (option B) recovers none of them either: every release from 7.6.3 to 8.0.1 fails the same 4 faces. In addition, the hinge and the driven plate lose faces in all of these releases, while the project's 7.6.1 meshes them.
