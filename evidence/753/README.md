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
- `test-fix.txt`: with the fix, no support inside the object on any layer, and there is interface on the cone.
  `[SupportMaterial]` 27/27, ctest 22/22.

An exploration on more shapes (not part of the test) gave, as interface length printed inside the object: cone with
28 degree sides 5.7 mm on 9 layers on master, 0 with the fix; with a 0.2 mm contact distance nothing is printed inside
the object on master either (the misplaced contact lands in the gap), but the interface on the cones grows with the fix
(28 degree cone: 153 to 194 mm).

## Corpus

`corpus-hashes.txt` (`run.sh`): the single-object corpus with snug, grid and organic support and the issue projects,
two runs of master and two of the fix: all G-code identical. None of these projects has branches dropped down with bottom
interface layers; the change only affects those.

## Not fixed here

Branches dropped down onto slopes with a bottom contact distance get only partial bottom interface; the index fix
alone does not close that gap (measured in the #750 r2 review). Follow-up #993.
