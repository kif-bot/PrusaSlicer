# #230 #231 #233: Organic support under painted support blockers

One cause for the three issues. The organic support subtracted the painted blockers from the
overhangs as they were. The snug and grid supports first expand the blockers by 0.1 mm, because
painted blockers project to strips that may leave narrow residues of the overhangs. With organic
support those residues became contact areas, and branches grew from them. The fix expands the
painted blockers by the same 0.1 mm in the organic support. Blocker volumes are subtracted as before.
Fix: `43d78affa4` with the review change `25ab7b2669` (only painted blockers expanded; the issue
projects give identical G-code with both), base master `d77966b7fb`; all measurements here are on
that base. Rebased on master `6e8c7ea3dc` as `780afe5f86` and `d7c06d62b1` (same diff).

All issue projects use organic support (#230 and #233 with support on the build plate only).

## Test
"SupportMaterial: Organic support respects painted blockers with narrow gaps": a slab tilted by
20°, its bottom painted with 2 mm blocker strips that leave 0.1 mm unpainted gaps. With one strip
unpainted there must be support (control); with all strips painted there must be none.

Master: 5519.6 mm of support with all strips painted (`master-test.txt`). Master also logs
"Impossible distance!" from `MutablePolygon.cpp` for the narrow residues. Fix: all pass
(`head-test.txt`).

## Issue projects
`blocked-support.txt` (`blocked2.py`): total support length, and the part of it lying up to 1.2 mm
below a painted down-facing triangle, for master, the fix and 2.9.7. The painted triangles are read
from the 3MF with `paint.py` in world coordinates (the item transform applied), which are the G-code
coordinates. The metric is approximate: triangles are binned by centroid, so a segment next to a
painted triangle can count and one under a large triangle with a distant centroid can be missed.
`overlay.py` draws the triangles whose centroid lies 0..1.2 mm above the layer.

- **#230** (infill modifier): master has 158,681 mm of support and 3,629 mm of it under blockers.
  The fix gives 66,092 mm and none under blockers. 2.9.7 gives 65,919 mm and none. The same project
  without the modifier gives 65,976 mm on master and with the fix.
  `png/i230-*-z54.05.png`: master has branches under the painted arches; the fix and 2.9.7 have none.
- **#231** (mirrored part): master has 26 mm under blockers in 10 layers, the fix none. Its support,
  27,636 mm, is close to the project without mirroring (27,607 mm, `i231nm`: the same project with
  the mirroring removed from the item transform).
- **#233**: partly fixed. Support under blockers goes from 544 to 352 mm (0.15 mm cells); 2.9.7 has
  662 mm. `png/i233n-{master,fix}-z{32.15,32.85}.png`, at the same heights: a branch cross-section
  inside the left painted region on master (about x 85.5, y 91.7) is gone with the fix in both
  slices. The slices don't show where that branch ends or attaches. The branch along the
  left edge of that region is the same in both. Blockers remove contact areas, not branch paths, so
  a possible explanation of the remainder is branches to unpainted overhangs passing near or under
  painted regions; where they attach was not traced. The project as saved fails to load on 3.0
  (the 0.2 mm nozzle preset import, #705); `i233n` is the same project with the nozzle diameter set
  to 0.25 mm. The report's 121 % scaled variant was not tested.

## G-code corpus
`corpus-hashes.txt`: master `d77966b7fb` against the fix, one run each: the issue projects and nine
standard models with snug, grid and organic support (three also with support on the build plate
only). Changed: the three issue projects above, and `A_upsidedown-grid`, `overhang-snug`,
`overhang-snug-bp` and `issue-i236_bed2`. The fix changes only the organic support; those four
use grid or snug support and differ between runs of master (`../236/repeat-runs.txt`). Three
of them match a master output seen there. `A_upsidedown-grid` does not: it had two results in four
master runs and a third in four runs of the #236 fix, and this is a fourth. It uses grid support,
which doesn't run the changed code. The organic outputs of the standard models are identical.

Print test: not done (label `needs-print-test`).
