# #731: Organic support SIGFPE with a support XY distance of 0

`TreeModelVolumes::calculateAvoidance` divides the maximum move by the step `1.9 * max(radius, min XY distance)`
as integers. For the avoidance of radius 0 with an XY distance of 0 the step is 0 and the division traps.
The fix keeps the step at least 1.9 * 0.05 mm. The code is the same in 2.9.7 (not run: no 2.9.7 build at hand).
Fix `2f735fc2ee` on master `b1872db96b`.

## Test
"SupportMaterial: Organic support with a zero XY separation": a sphere (radius 20 mm, 36 x 18 segments) with
organic support and XY separation 0. Master (`master-test.txt`): SIGFPE. Fix (`head-test.txt`): passes, and
`[SupportMaterial]` and ctest (22/22) pass.

## CLI
`sphere.py N` writes the sphere; sliced with `slice.sh` and `--support-material everywhere
--support-material-style organic --support-material-xy-spacing 0`. Master: "Floating point exception" (exit 136)
for N = 36, 72 and 360; with XY 0.01 mm it slices. Fix: all three slice; the support length is close to master's
with XY 0.01 mm (`cli-support-lengths.txt`: 4,203 vs 4,358 mm for N = 36, 2,649 vs 2,648 mm for N = 72).

## G-code corpus
`corpus-hashes.txt` (`corpus.sh`, `runhash.py`): master against the fix, one run each. 45 of 46 outputs are
identical. `overhang-grid` differs: grid support doesn't use this code, and its two hashes are the two results
master itself produces between runs (#713, `evidence/235/repeat-runs.txt`). The step changes only when both the
branch radius and the XY distance are below 0.05 mm, which the corpus settings never have.

Print test: not done (label `needs-print-test`).
