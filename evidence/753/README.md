# #753: Organic support: bottom contacts of dropped-down branches are one layer off

Branch `epic/20-organic-dropdown-contacts` (commit `2a542900f1`), on master `b92a3fb653`.

`OrganicSupport.cpp`, `organic_draw_branches`: a branch that ends on the object without reaching it gracefully is
extended down along the object, one extra slice per layer. The bottom contacts are indexed like the slices, and after
the drop down `slices[0]` is the lowest extra slice. The loop started at `size() - 2`, so the contact computed for
`bottom_extra_slices[i]` (layer `layer_begin - i - 1`) was stored one layer lower, and the lowest extra slice got none.
The fix starts the loop at `size() - 1`.

## Test

"SupportMaterial: Organic support dropped down onto a slope has its bottom contact at its own layer": a plate 12 mm
above the bed on a corner post, over a cone 30 mm wide and 4 mm high (15 degree sides). Organic support, 2 top and
2 bottom interface layers, no top or bottom contact distance, no thick bridges.

- `test-master.txt`: on master, support interface is printed inside the cone, at the same height as the cone's layers,
  on 8 layers (print_z 2.0 to 3.4, 0.5 to 4.9 mm per layer, 26.6 mm in all): the contact computed for a layer printed one layer lower.
  8 assertions fail.
- `test-fix.txt`: with the fix, no support inside the object on any layer, and there is interface on the cone (the first
  version of the test; the r1 round made the check on the cone stricter, see below).
  `[SupportMaterial]` 27/27, ctest 22/22.

The logs print `MutablePolygon ... Impossible distance!` errors on master and with the fix alike; they come from
other support code and are unrelated.

## r1 review round (`r1/`, test commit `c1107235e3`)

- The positive check of the test now counts only the interface standing on the cone (over its footprint, outside its
  layer at each height, below z 5). `r1/over-cone-per-layer.txt` (printed by a temporary output in the test during that round, not in the committed
  test): on master 62.5 mm, starting at z 2.2; with the fix
  140.9 mm, starting at z 2.0 (the lowest dropped layers get their contacts). The test requires more than 100 mm.
- `r1/test-master.txt`: on master 9 assertions fail (the 8 layers with interface inside the cone, and 62.5 mm over the
  cone). `r1/test-fix.txt`: with the fix the test passes, `[SupportMaterial]` 27/27.
- `r1/models.txt` (`r1/run-models.sh`): organic support on 6 standard models resting on the object, with 2 bottom
  interface layers and a contact distance of 0 and 0.2 mm, master against the fix. Only `extruder_idler` with no
  contact distance changes: 7 of 190 layers, +3.6 mm interface and +5.8 mm support. The other 11 slices are identical,
  so dropped-down branches with bottom interface are rare on these models. (`gdiff.py --max 6` lists 6 of the 7
  changed layers.)
- Merge-result build of the PR head `c1107235e3` with master `40fb171eca`: `[SupportMaterial]` 27/27, ctest 22/22.

## Corpus

`corpus-hashes.txt` (`run.sh`): the single-object corpus with snug, grid and organic support and the issue projects,
two runs of master and two of the fix: all G-code identical. The change only affects branches dropped down with bottom
interface layers; see `r1/models.txt` for models where that happens.

## Not fixed here

Branches dropped down onto slopes with a bottom contact distance get only partial bottom interface; the index fix
alone does not close that gap (measured in the #750 r2 review). Follow-up #993.
