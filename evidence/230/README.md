# #230 #231 #233: Organic support under painted support blockers

One cause for the three issues. The organic support subtracted the painted blockers from the
overhangs as they were. The snug and grid supports first expand the blockers by 0.1 mm, because
painted blockers project to strips that may leave narrow residues of the overhangs. With organic
support those residues became contact areas, and branches grew from them. The fix expands the
blockers by the same 0.1 mm in the organic support. Fix: `43d78affa4`, base master `d77966b7fb`.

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
below a painted down-facing triangle, for master, the fix and 2.9.7.

- **#230** (infill modifier): master has 158,681 mm of support and 3,629 mm of it under blockers.
  The fix gives 66,092 mm and none under blockers. 2.9.7 gives 65,919 mm and none. The same project
  without the modifier gives 65,976 mm on master and with the fix.
  `png/i230-*-z54.05.png`: master has branches under the painted arches; the fix and 2.9.7 have none.
- **#231** (mirrored part): master has 26 mm under blockers in 10 layers, the fix none. Its support,
  27,636 mm, matches the project without mirroring (27,607 mm).
- **#233**: partly fixed. Support under blockers goes from 544 to 352 mm (0.15 mm cells); 2.9.7 has
  662 mm. `png/i233n-master-z32.85.png` shows a branch standing inside a painted region on master;
  with the fix (`png/i233n-fix-z32.15.png`, the worst remaining layer) the flagged support runs
  along the edges of the painted regions. Blockers remove contact areas, not branch paths, so
  branches to unblocked overhangs may still pass under painted regions. The project as saved
  crashes on load (a separate problem); `i233n` is the same object saved again.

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
