# #235: Bottom contact printed as an interface with zero bottom interface layers

With bottom interface layers set to 0, the bottom contact (the first support layer standing on the
object) is a base layer. When the support regions could not be merged (here: a separate interface
extruder), `generate_support_toolpaths` (`SupportCommon.cpp`) merged that bottom contact into the
top contact printed at the same height, and printed it as an interface with the interface
extruder. In the other order, an interface printed at the same height could be merged into the
bottom contact and printed as support. The fix keeps the bottom contact a base layer and the top
contact and the interface interfaces. Same in 2.9.7 (the code is unchanged since).
Fix `aa0a9bb201` on master `80209e5523` (the measurements here unless stated); rebased as `0ca29e207c`,
then the test got a check of the neighbouring top contact (PR head).

## Test
"SupportMaterial: Without bottom interface layers the bottom contact is not an interface": a plate
supported from a low block, and next to it a plate whose top contact prints at the same height as
the bottom contact on the block. Interface on extruder 2, support on extruder 1, bottom interface
layers 0, no thick bridges, support layers no higher than the object layers (so both contacts are
0.2 mm high and can merge, as with the reporter's XL profile).
Master (`master-test.txt`): no support at the bottom contact over the block, 234 mm of interface
there. Fix (`head-test.txt`): passes. PR head with the added check that the top contact under the
other plate at the same height stays an interface (`head-test-pr.txt`): passes, with `[SupportMaterial]`.

## Reporter's project (`issue-i235`)
`i235-layers.txt` (`difflayers.py`): the normalized G-code differs on layers z 36, 36.2 and 36.4. On
z 36 and 36.4 the per-role multisets of undirected XY extrusion segments with their E are equal (only the
order, travels or feed rates can differ); on z 36.2 the support and the interface extrusions differ. `i235-roles.txt` (`roletool.py`, total path length per role and tool on each
layer, rounded) has its only difference on z 36.2 too. Over the low part, master prints the bottom
contact as interface with T1 (8,606 mm of interface on that whole layer); with the fix the interface on
that layer is 4,220 mm (the top contact under the other part) and the bottom contact is support with T0
(110 → 617 mm on that layer, sparser pattern). `png/i235-{master,fix}-z36.2.png`: the left block is
dense interface on master, base support with the fix.

## G-code corpus
`corpus-hashes.txt`: master against the fix, one run each, issue projects and standard models with
snug, grid and organic support. Besides `issue-i235`, five outputs differ. None of them has the
conditions of the change. The fix changes what `generate_support_toolpaths` does only when the support
regions cannot be merged (`can_merge_support_regions` false, for example support and interface on
different extruders) and an interface layer count is 0; when they can be merged, the new code takes the
same branch as master for every interface setting. The effective settings of all five outputs are
`support_material_extruder = 0` and `support_material_interface_extruder = 0` (`extruders.txt`, from the
G-code config block; the standard models are sliced by `slice.sh` with the CLI's default profile,
`issue-i234` with its project settings).
`repeat-runs.txt`, last block: eight runs each of these five outputs on master 6df3d415ee and on the
rebased fix (`repeat727.sh`). All five vary between master runs across the recorded batches (#713):
four within this last batch, `A_upsidedown-snug` in the earlier ones. For each the most frequent
master result of the last batch is also a fix result. Some rare results were seen only on one side in
these few runs: master `A_upsidedown-grid` 354dfd… and a004a8…; fix `A_upsidedown-snug` 4deacb… and
f0d406… (f0d406… also in the earlier fix runs), and the corpus run's fix `A_upsidedown-grid` 0a2ceb…,
which did not recur. Earlier runs on master 80209e5523 and on the #710 head d7c06d62b1 are listed above them.

Print test: not done (label `needs-print-test`).
