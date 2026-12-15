# #347 round 2 (review r1 of PR #989)

Builds: Release, the branch head on master `40fb171eca`, built three times in one tree: `Brim.cpp` of master,
`Brim.cpp` of the first PR commit `7f5dbcf26d` ("old head") and the round 2 head ("r2"). The tests, `StepsInvalidation.cpp`
and `test_print.cpp` are the round 2 versions in all three. Slicing via the CLI, MK4 0.4 profiles unless the case
says otherwise. G-code compared with `scripts/cmp3.py` (all extrusions of all layers, arcs sampled, 3 decimals).

## S2: no brim in the voids of a sparse first layer

20 mm cube, `--bottom-solid-layers 0`, brim 5 mm `outer_and_inner`, fill density 0 % or 15 % (and the tube-in-tube
at 15 %). The first PR commit clipped the slice to the whole printed area, so the gaps between the sparse extrusions
became holes of the slice and got an inner brim. Round 2 clips to the outer contours of the printed area only.
([s2.md](s2.md))

| case | master vs r2 | old head vs r2 | Skirt/Brim master / old head / r2 (mm) |
|---|---|---|---|
| cube, 0 % | identical | Skirt/Brim only | 533.8 / 619.7 / 533.8 |
| cube, 15 % Classic | identical | Skirt/Brim only | 533.8 / 556.6 / 533.8 |
| cube, 15 % | identical | Skirt/Brim only | 533.8 / 557.2 / 533.8 |
| tube in tube, 15 % | identical | identical | 1920.1 / 1920.1 / 1920.1 |

| old head (15 %) | r2 (15 %) |
|---|---|
| ![old head](png/oldhead-s2-cube-d15.png) | ![r2](png/r2-s2-cube-d15.png) |
| ![old head](png/oldhead-s2-cube-d0.png) | ![r2](png/r2-s2-cube-d0.png) |

New Catch2 section (same scenario, "A 20 mm cube without bottom layers ..."): no brim point inside the bounding box
of the layer-0 extrusions, 0 % and 15 %.

- master: green (0 / 0 points); the wedge section of the scenario fails there as in round 1 ([log](tests/new-tests-master.txt)).
- old head: **red**, 40 points (0 %) and 150 points (15 %) ([log](tests/s2-test-oldhead.txt)).
- r2: **green** ([log](tests/new-tests-r2.txt)).

## Comparison set at r2

All 33 cases of round 1 ([corpus-r2.md](corpus-r2.md)): r2 is identical to the old head in all of them, so the round 1
result stands: 23 identical to base `40fb171eca`, 10 changed in Skirt/Brim only, with the same brim lengths (reporter
project 3232.5 -> 3158.9 mm).

## Tests at r2

- `[SkirtBrim],[Skirt],[Brim]`: 6/6 test cases, 222 assertions ([log](tests/skirtbrim-r2.txt)).
- `[PrintApply]`: 12/12 test cases, incl. the fill density case that now expects `psSkirtBrim` ([log](tests/printapply-r2.txt)).
- Full ctest: 22/22 suites ([summary](tests/ctest-r2-summary.txt)).

## Factor 0.5 and ordinary models (N1)

Brim of the ordinary models of round 1 against the factor 1000 run (never clips, equals master) of the study build.
Study build on master `a7e6d37293` (round 1 factor study, N3), factor from the environment.
([factor-ordinary.md](factor-ordinary.md))

| case | 0.5 | 0.75 | 1.0 | 2.0 |
|---|---|---|---|---|
| cube | changed (-0.3 mm brim) | same | same | same |
| cube, Classic | changed (-0.3 mm brim) | same | same | same |
| cube + skirt | changed (-0.4 mm brim) | same | same | same |
| cube, 3 instances | changed (-0.5 mm brim) | same | same | same |
| mushroom + support | changed (-0.3 mm brim) | same | same | same |
| duplo x3 | changed (-1.4 mm brim) | same | same | same |
| cube no brim + skirt, tube-in-tube (3), oo x2, duplo Classic | same | same | same | same |

At 0.5 the grown extrusions no longer cover the corners of a plain cube, so its brim changes; from 0.75 up all of these
are identical.

## Timing (N6)

12 tube-in-tube instances, inner and outer brim, wall time of the whole CLI slice, three runs per build in the same job
on a shared host: master 9.4 / 7.5 / 5.2 s, old head 19.1 / 9.8 / 7.9 s, r2 3.1 / 3.3 / 3.0 s. The spread between runs
of one build is larger than any difference between builds (the host load changed during the job), so this shows no
measurable cost, but it is no benchmark of the brim step.
