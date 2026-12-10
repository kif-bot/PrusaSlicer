# #144: With soluble support, overhangs the support does not reach are not bridged

Fixed on branch `epic/16-soluble-bridges`, head `627f1dd6cf` (on master `28e1fe1444`): `9ba8cb2fe2`
(round 0) and `627f1dd6cf` (round 1, review of PR #784).

## Cause
`PrintObject::detect_surfaces_type` (`PrintObject.cpp`) types the part of a layer hanging over the
layer below as `stBottomBridge`. With soluble support, that is with support enabled and contact
distance 0, it typed it as `stBottom` in the **whole object**: the bottom is squished against the
soluble interface instead of bridged. Where the support does not reach the overhang, nothing is
under it, and it was printed as solid infill over air:
- support on enforcers only (an overhang without an enforcer);
- support over a blocker;
- support enforced for the first layers only (`support_material_enforce_layers`), above them.

## Fix
An overhang is `stBottom` only where the support reaches it:
- the whole overhang with automatic support (`support_material` everywhere) or in the enforced
  layers, minus the support blockers (modifier volumes and painted facets);
- plus the part over the support enforcers (modifier volumes and painted facets).

The rest of it is `stBottomBridge`. Enforcers and blockers are sliced as the support generator
slices them (`slice_support_enforcers` / `slice_support_blockers` and
`project_and_append_custom_facets`).

Known limits:
- Support from the build plate only is still treated as reaching every overhang, as on master.
- With soluble support, `PerimeterGenerator` still turns off overhang perimeters in the whole
  object. Both are proposed as follow-ups.

## Tests
`tests/fff_print/test_bridges.cpp`, "With soluble support only the overhangs reached by the
support are not bridged": a 40 x 10 mm roof on three posts over two gaps 14 mm wide, contact
distance 0. The bridge infill is measured on the first layer of the roof (z 6.2), over each gap.
- Support on enforcers only, with an enforcer under the left gap: only the right gap is bridged.
  Fails on master (no bridge at all).
- Support everywhere with a blocker under the left gap: only the left gap is bridged. Fails on
  master (no bridge at all).
- Support everywhere: neither gap is bridged (a guard, passes on master).

Round 1 (the roof is split in two halves, so that the bottom of the left one can be painted):
- Support on enforcers only, enforced in the layers up to the roof: neither gap is bridged; enforced
  in the first 2 layers only: both gaps are bridged. The latter fails on master.
- Support on enforcers only, with an enforcer painted on the bottom of the left half: only the right
  gap is bridged. Fails on master.
- On a print already sliced with both gaps bridged, an enforcer painted under the left gap, or the
  support enforced up to the roof, followed by `Print::apply`: the bridges follow. Both fail on
  round 0, which kept the old surface types.
- A bridge over both gaps runs along X across the middle post; its lines are split at the middle
  between the gaps.

Round 1 transcripts, each built with the test of the head: `test-on-master.txt` (6 of 13
assertions fail; the in-place case stops at its first requirement), `test-on-round-0.txt` (3 of
20 fail: the two in-place changes), `test-on-head.txt` (20 pass), `bridging-tests-on-head.txt`
(`[Bridging]`, 204 pass), `fff-print-tests-on-head.txt` (all of `fff_print_tests`, 376084 pass).
`ctest-on-head.txt` is the full ctest on the head's code with the test before its last two fixes
(the split of the bridge over both gaps, and painting through `set_data()`, which touches the
timestamp `Print::apply` compares): 21 of 22 suites pass, `fff_print_tests` failing on those two
test faults only; `fff-print-tests-on-head.txt` reruns that suite with the fixed test.

## G-code corpus
The 54 models of the E15 corpus (`../e15-corpus/`), sliced with the XL profile, `--arc-fitting
disabled --support-material-contact-distance 0` and `--support-material everywhere` or
`--support-material enforcers_only`, master against the fix (on master `03a39a4f18`, the same
change). `changed-files.txt` lists the total length per extrusion role of every changed G-code
file. `i135` and `i148` fail to slice with this profile on both.
- Support everywhere: no model changes.
- Support on enforcers only (the models have no enforcers): 41 models change, all from solid
  infill to bridge infill over the overhangs no support is under (with small shifts of the top
  solid infill above some of them). `sheets/enforcers-only.png`
  (master left, head right): `i153-Overhang` z 3.8 and `i156-Issue_9047` z 4.2.

The corpus was not rerun for round 1: its runs have no support enforced in layers
(`support_material_enforce_layers` 0, where the blockers are not affected) and no change of a print
already sliced (the command line slices once).

## Rebased onto master `d15093b9bc`
After #777 (#141) merged, the branch was rebased onto master `d15093b9bc`. The only conflict was an include line in `test_bridges.cpp`. Head `a4de76ebdf`. In `rebased/`:
- `test-on-head.txt`: the scenario, 20 assertions pass;
- `bridging-tests-on-head.txt`: `[Bridging]`, 234 pass (with the scenario of #777);
- `ctest-on-head.txt`: all 22 test suites pass.

## Merge result on master `0f0072fd7f`
Master gained #803 after the rebase. #803 changes `StepsInvalidation.cpp` too: `complete_objects` now also invalidates the support. With soluble support, the hook of this PR then also invalidates the preparation of the infill. The head `a4de76ebdf` was merged locally onto master `0f0072fd7f` (no conflict) and built once, -j8. In `merge-result/`:
- `test-on-merge-result.txt`: the scenario, 28 assertions pass. This includes a local probe that is not part of the PR:
  - on the print already sliced with soluble support, `complete_objects` is turned on and the print updated in place;
  - `posPrepareInfill` is then no longer done, and after slicing both gaps are bridged as before (292 and 285 mm);
  - with contact distance 0.2 (no soluble interface), the same toggle leaves `posPrepareInfill` done.
- `Bridging-tests-on-merge-result.txt`: `[Bridging]`, 242 pass (234 + the probe);
- `SupportMaterial-tests-on-merge-result.txt`: `[SupportMaterial]`, 189 pass;
- `PrintApply-tests-on-merge-result.txt`: `[PrintApply]`, 54 pass;
- `ctest-on-merge-result.txt`: ctest `-j4`, 21 of 22 suites pass.

`slic3r-shared-tests` failed one assertion in a Lua plugin-discovery test. A memory-bomb script hit the time limit before the memory limit, on a loaded server. Run alone on the same build, that test passes 3 times out of 3. It is unrelated to this PR and filed as #827.
