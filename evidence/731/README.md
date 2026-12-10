# #731: Organic support SIGFPE with a support XY distance of 0

`support_material_xy_spacing` allows 0 (minimum 0 in the configuration definition, no other validation), and grid
and snug support handle it. Organic support divided by zero:
- Avoidance: `TreeModelVolumes::calculateAvoidance` divides the maximum move by `1.9 * max(radius, min XY distance)`
  as integers. For the avoidance of radius 0 with XY 0 that is 0.
- Branch movement: `TreeSupport.cpp` divides by, and `safe_offset_inc` steps by, the minimum XY distance plus the
  minimum feature size, which is added only when both contact gaps are at least one layer. With XY 0 and, for
  example, a bottom contact distance of 0.05 mm at 0.2 mm layers, that is 0.
2.9.7 has the same code and crashes the same way (`cli.txt`).

Fix `870b1e0045` on master `b1872db96b`: `TreeSupportSettings` treats an XY distance below 0.01 mm as 0.01 mm, next to the
0.1 mm minimum it already applies to soluble supports. Both steps derive from it. The clearance only grows.
The first revision of the PR (r1) put a minimum on the avoidance step instead; that leaves the branch movement case
(`test-stepfloor.txt`, `cli.txt`).

## Test
"SupportMaterial: Organic support with a zero XY separation": a sphere (radius 20 mm, 36 x 18 segments), organic
support, XY 0, with a bottom contact distance of 0.2 mm and of 0.05 mm. Master: SIGFPE in the first case
(`test-master.txt`). r1 fix: SIGFPE in the second (`test-stepfloor.txt`). Fix: both pass (`test-fix.txt`);
`[SupportMaterial]` and ctest 22/22 pass (`head-test.txt`).

## Output changes
- `xy-sweep.txt` (`xy731.sh`): nine standard models with organic support at XY 0.005, 0.01, 0.02 and 0.05 mm.
  At 0.005 mm six models change. Four now give exactly their 0.01 mm result (bridge, frog_legs, overhang,
  U_overhang), `A_upsidedown` one of its 0.01 mm results, and `extruder_idler` a result of its own (code outside
  `TreeSupportSettings` still uses the configured distance). At 0.01 mm and above all are identical
  except `A_upsidedown` (0.01 and 0.05 mm). Six repeated runs (`rep731.sh`) give 5 to 6 different results for
  `A_upsidedown` on master and on the fix, with shared results (#713).
- `corpus-hashes.txt` (`corpus.sh`, `runhash.py`, default settings): 44 of 46 outputs identical. `A_upsidedown-grid`
  and `i234` (grid) differ. Grid support doesn't use `TreeSupportSettings`, and both vary between master runs (#713,
  `evidence/235/repeat-runs.txt`).
Hashes cover the normalized G-code from the first layer (comments, M73 and M117 dropped). `i231` and `i231nm` are
written as binary G-code; they are hashed after conversion to text (`bg2a`).

Print test: not done (label `needs-print-test`).
