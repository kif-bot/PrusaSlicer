# #130, option A: a vase layer retracts at its layer change only if the move needs it

Evidence for the PR of the #130 decision (epic #14), head `6c483e85e0` on master `9aad4e85e6`. The
defect part of #130 (the wipe at a vase layer change) was fixed before; its evidence is in the
parent directory.

The owner chose option A: a spiral vase layer retracts at its layer change only when the move to its
start needs a retraction, as with *Retract on layer change* off. That is the rule of
`GCodeGenerator::needs_retraction()`: the move is at least *Minimum travel after retraction*
(`retract_before_travel`) long, and *Only retract when crossing perimeters* does not skip it (it
never applies in a vase layer, which has no infill).

## Tests

`tests/fff_print/test_shells.cpp`, `[SpiralVase]`:
- new: "A spiral vase layer retracts at its layer change only when the move needs it". A vase print
  with *Retract on layer change* on; it counts the de-retractions inside the spiral:
  - a 20 mm cube, whose spiral continues in place: none;
  - a flat pyramid, whose seam moves by about 0.28 mm per layer, with a minimum travel of 2 mm:
    none;
  - the same pyramid with a minimum travel of 0.1 mm: some (the move needs a retraction).
- changed: "Spiral vase de-retracts what is retracted at a layer change with wipe" (the test of the
  defect fix) now slices the flat pyramid with a minimum travel of 0.1 mm. On a cube its layer
  changes do not retract any more, and it needs retractions to check.

| file | content |
|---|---|
| `tests-master.txt` | master with the new tests: the cube (97 de-retractions) and the pyramid with 2 mm (44) fail; the pyramid with 0.1 mm and the changed test pass |
| `tests-head.txt` | the head: `[Shells]` passes (43593 assertions in 5 test cases); `[SpiralVase]` with every check; the full ctest: 22/22 suites. The ctest build had master's `test_multi.cpp` (the build directory also serves another PR) |

## G-code corpus

`corpus.sh <build-dir> <out-dir> <input-dir>` slices the model of #130 (a water bottle) and a 20 mm
cube in spiral vase with the #130 profiles of `evidence/130`: XL 2T, *Retract on layer change* on,
0.8 mm retraction (`vase-len`) or firmware retraction (`vase-fw`), wipe on, and a minimum travel of
0. It also derives `vase-len-travel15` with a minimum travel of 1.5 mm, the value of the Prusa XL
and MK4 print profiles. `vasecount.py` counts the retractions inside the spiral (`vasecount.txt`):

| G-code | master: retractions in the spiral | head |
|---|---|---|
| bottle, `vase-len-travel15` | 1246 (every vase layer) | 0 |
| bottle, `vase-len` (minimum travel 0) | 1246 | 1246 |
| bottle, `vase-fw` (minimum travel 0) | 1246 | 1246 |
| cube, `vase-len` / `vase-fw` (minimum travel 0) | 176 / 174 | 176 / 174 |

With a minimum travel of 0, every move needs a retraction, even one of zero length: the check is
`travel.length() < retract_before_travel`, which is never true for 0. So every vase layer change
retracts, wherever the layer starts (in the cube, about 0.9 mm from where the layer below ended).
These G-codes are identical on master and the head. That is the rule of option A, the
same as for a layer change with *Retract on layer change* off.

`corpus-summary.txt` and `corpus.diff` (`compare.sh` of `evidence/129`, run in this directory):
only `vase-len-travel15` changes. Each vase layer loses its `G1 E-.8 F2100` and `G1 E.8 F1500`, and
the feed rates change slightly (e.g. `G1 F1506` to `G1 F1498`): the layer is a little shorter in
time, so the cooling slowdown to the minimum layer time changes.

The reporter's own G-code (attached to the original report, 2.5.0) had *Retract on layer change*
off, firmware retraction and a minimum travel of 0. It has 392 `G10` in 1250 layers, from the layers
where the start of the layer moves. Option A does not change that configuration. Whether a vase
layer should never retract at its layer change, as the spiral vase drops the travel to its start
anyway, is a separate question (#690).

Not verified: a print on a printer.
