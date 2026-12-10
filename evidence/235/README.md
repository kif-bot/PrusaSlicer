# #235: Bottom contact printed as an interface with zero bottom interface layers

With bottom interface layers set to 0, the bottom contact (the first support layer standing on the
object) is a base layer. When the support regions could not be merged (here: a separate interface
extruder), `generate_support_toolpaths` (`SupportCommon.cpp`) merged that bottom contact into the
top contact printed at the same height, and printed it as an interface with the interface
extruder. In the other order, an interface printed at the same height could be merged into the
bottom contact and printed as support. The fix keeps the bottom contact a base layer and the top
contact and the interface interfaces. Same in 2.9.7 (the code is unchanged since).
Fix `aa0a9bb201` on master `80209e5523` (all measurements here); rebased as `0ca29e207c`.

## Test
"SupportMaterial: Without bottom interface layers the bottom contact is not an interface": a plate
supported from a low block, and next to it a plate whose top contact prints at the same height as
the bottom contact on the block. Interface on extruder 2, support on extruder 1, bottom interface
layers 0, no thick bridges, support layers no higher than the object layers (so both contacts are
0.2 mm high and can merge, as with the reporter's XL profile).
Master (`master-test.txt`): no support at the bottom contact over the block, 234 mm of interface
there. Fix (`head-test.txt`): passes.

## Reporter's project (`issue-i235`)
`i235-roles.txt` (`roletool.py`): only layer z 36.2 changes. Over the low part, master prints the
bottom contact as interface with T1 (8,606 mm of interface on that layer); with the fix the interface
there is 4,220 mm (the top contact under the other part) and the bottom contact is support with T0
(110 → 617 mm, sparser pattern). `png/i235-{master,fix}-z36.2.png`: the left block is dense
interface on master, base support with the fix.

## G-code corpus
`corpus-hashes.txt`: master against the fix, one run each, issue projects and standard models with
snug, grid and organic support. Besides `issue-i235`, five outputs differ. None of them has the
conditions of the change: the corpus uses one extruder for support and interface, so the support
regions can be merged and the fix takes the same branch as master.
- `A_upsidedown-grid`, `overhang-snug`, `issue-i234`: vary between master runs (`../236/repeat-runs.txt`, #713).
- `overhang-grid`, `A_upsidedown-snug` (`repeat-runs.txt`): the fix's result appears in master runs
  too (`overhang-grid` 02b179… once in eight runs, `A_upsidedown-snug` d9c2db… in most).

Print test: not done (label `needs-print-test`).
