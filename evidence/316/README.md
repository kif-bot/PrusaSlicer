# #316: painted seams with XY size compensation

Fix: commits 94ae5487cd (`SeamPlacer: Find painted seams on slices with XY size compensation`)
and ab8d503f54 (`SeamPerimeters: Keep a loop that the XY size compensation fused`, review round 1)
on branch `epic/316-painted-seam-xy-compensation`.
Base: master 2bfd71ff30. Triage: `evidence/39`.

## Root cause

The seam perimeters are built from the slices, and the slices already carry the XY size
compensation. `Perimeter::create` (`SeamPerimeters.cpp`) undid only the elephant foot compensation
of the first layer. The painting is looked up within 0.05 mm of the perimeter points
(`SeamPlacer.cpp`), so with a compensation of 0.1 mm or more the points miss the painted facets.

## Fix

- `get_perimeters` (`SeamPlacer.cpp`) passes the XY size compensation that was applied to each
  object into the layer infos. As in `PrintObjectSlice.cpp` (the positive part in
  `slice_volumes_inner()`, the negative part in `PrintObject::slice_volumes()`) and
  `PrintApply.cpp`, it is 0 for a multi-material painted object printed with more than one
  extruder.
- `Perimeter::create` offsets the polygon by the elephant foot compensation minus the XY size
  compensation, so its points lie on the model surface again.
- The lslices of the layer and of the layer below get the same offset in `LayerInfo::create`.
  They classify the points as overhanging or embedded, so the classification still compares
  like with like.
- If the offset does not give exactly one polygon, the polygon is kept as sliced. That happens
  when it vanishes, or when a positive compensation fused two parts into one loop and the
  shrink splits them again. No single part follows the whole extrusion loop, and keeping the
  sliced polygon is the behaviour of the base commit.
- Nothing changes when the XY size compensation is 0.

## Reproducer test (first commit)

`tests/fff_print/test_seam_perimeters.cpp`, "Painted seam holds with XY size compensation".
- The model is a 64-facet r10 cylinder, 10 mm high, with a seam enforcer painted on the side
  facets that face +X (within 7°).
- It is sliced with `xy_size_compensation` 0, 0.15 and -0.1, each with
  `elefant_foot_compensation` 0 and 0.2.
- Every external perimeter must start within 10° of +X.

| xy_size_compensation | elefant_foot 0, master | elefant_foot 0.2, master | head (both) |
|---|---|---|---|
| 0 | pass | pass | pass |
| +0.15 | 50/50 seams off the strip (worst 89.9°) | 50/50 off (worst 90.0°) | pass |
| -0.1 | 50/50 off (worst 90.0°) | 50/50 off (worst 87.1°) | pass |

Full outputs: `tests/test-master.txt` (4 failed assertions) and `tests/test-head.txt` (all 18 passed).
The test file used for the master run is the same test before clang-format.
Full ctest on head: 22/22 suites passed (`tests/ctest-head.txt`).

## Review round 1 (commit ab8d503f54)

New tests in the same file:
- "Perimeter undoes the XY size compensation": `Perimeter::create` on a 5 mm square, as a contour
  and as a hole (clockwise), with xy +0.15 and -0.1 and elephant foot 0 and 0.2. The points must
  lie on the model surface, so the offset has the right sign for both orientations.
- "Perimeter keeps a loop that the XY size compensation fused": two 5 mm squares joined by a
  0.2 mm neck, xy +0.15. The perimeter must still cover both squares.
- "Painted seam holds with XY size compensation" gets a `bore` section. A tube is made of an r10
  cylinder and an inverted r4 cylinder, with an enforcer painted on the bore wall at +Y only. Every
  bore loop must start within 10° of +Y.

| run | result |
|---|---|
| base 2bfd71ff30 + the new integration test (the two unit tests need the new `LayerInfo` field and were left out) | 8 of 36 assertions fail: cylinder and bore, 50/50 seams off the strip at +0.15 and -0.1 (cylinder up to 90°, bore 78.8°); xy 0 passes (`tests/r2-master.txt`) |
| first commit 94ae5487cd + all new tests | 1 of 58 fails: the fused loop keeps only the right square (min x 6.15) (`tests/r2-r1.txt`) |
| head ab8d503f54 | all 58 pass (`tests/r2-head.txt`); all `[Seams]` tests: 43 cases, 211 assertions pass (`tests/r2-head-seams.txt`) |
| head ab8d503f54, full ctest | 22/22 (`tests/ctest-r2-head.txt`) |

Corpus, head ab8d503f54 against the first commit: the whole list was sliced again. Every slice is
identical apart from the 6 metadata lines. The only exception is `i173`, which is random
(fuzzy skin painting) (`corpus-r1-vs-r2.txt`). Against master the picture is unchanged
(`corpus-compare-r2.txt`). `scripts/r2-*.sh` swap the changed files between the three versions
and run the builds.

Not added: a multi-material case. Such a test passes on the base commit too, so it only guards
against the rule drifting from slicing. Multi-material painting also splits the perimeters into
regions per extruder, so the loop start check needs a different model. The rule is now documented
next to every copy.

## Painted cylinder in the CLI (before / after)

The cylinder is `painted_cyl.3mf` from `scripts/gen_models.py`, sliced with Core One 0.4 HF,
0.20mm SPEED, Prusament PLA (elephant foot 0.2), arc fitting on. `scripts/an316.py` reports
on how many layers the external perimeter starts on the painted strip (`painted_cyl.txt`).

| model | xy_size_compensation | master | head |
|---|---|---|---|
| painted | 0 | 50/50, 0.02 mm from the strip | 50/50, 0.02 mm (identical G-code) |
| painted | +0.15 | 0/50, 14.61 mm away | **50/50, 0.00 mm** |
| painted | -0.1 | 0/50, 13.30 mm away | **50/50, 0.03 mm** |
| painted, elephant foot 0 | +0.15 | 0/50, 14.61 mm away | **50/50, 0.00 mm** |
| painted, elephant foot 0 | -0.1 | 0/50, 14.25 mm away | **50/50, 0.03 mm** |
| unpainted | 0 / +0.15 / -0.1 | default seam at -87° / -90° / -84° | same |

## Corpus

`scripts/list.txt` lists the slices. `scripts/slice.sh` runs at most 4 in parallel.
- The models are the generated E39 triage models (`scripts/gen_models.py` and the generators in
  `evidence/39/scripts`), and the E18 projects `i166`-`i173`, which are not included here.
- The list also has variants with `--xy-size-compensation 0.15` and `-0.1`, and scarf seam
  variants.

`scripts/compare.sh` diffs the master and head G-code, ignoring the generator line
(`corpus-compare.txt`). `scripts/cmp316.py` compares the xy variants (`corpus-xy.txt`).

### xy_size_compensation 0: unchanged

- All 44 other slices without XY compensation differ in exactly 6 lines: the time stamp and the
  random config/object ids in the metadata block.
- The exception is `i173` (2 beds). That project has fuzzy skin painting, which is random by design.
  Two head runs differ from each other as much as master and head do (`i173-rerun.txt`).

### Painted cylinder with ±compensation: only the seam moves

On all 4 variants, the external and inner perimeter starts move by 12.7-14.4 mm onto the painted
strip on every layer. The total extruded length and E per role change by at most 0.0009 %. That
change comes from where the loops are cut, from the seam gap and from the wipe.

### Unpainted models with ±compensation: seam choice may differ

The seam is now chosen on the uncompensated (model) geometry rather than on the offset slice,
so the seam choice of unpainted models can change.

| slice | external perimeter starts moved | extruded length / E per role |
|---|---|---|
| unpainted_cyl ±, box_h20 +0.15 | 0 | ≤ 0.0004 % |
| cup_h20 ±, bridge_cyl ±, lidbox_h20 -0.1 | 1-65 starts, by 0.01-0.03 mm | ≤ 0.0053 % |
| rbox_r6_h20 -0.1 | all, by 0.6-1.8 mm along the same rounded corner | 0.0003 % |
| box_h20 -0.1, rbox_r6_h20 +0.15, i167 +0.15 | some loops switch to another, symmetric corner | ≤ 0.0002 % |
| scarf_cyl (scarf seam) +0.15 | 49/50, by 0.19 mm | 0.17 % (the scarf ramp follows the seam) |

For the corner switches, see `corpus-seam-spots.txt`:
- Every model still has one aligned seam spot per loop.
- With `box_h20` at -0.1, head picks the same corner as with compensation 0. Master picked
  the opposite corner.
- With `i167` at +0.15, the number of distinct seam spots goes from 31 on master to 2 on head.

Other differences:
- Lines with the same content that swap places, and changed `M73` progress lines, come from the
  slightly different travel and time estimate.
- `i173` at -0.1 is again fuzzy skin noise.
