# #771 merge result: round trip on master `d61f8241ca`

Merge commit `3ba808b5ed`: master `d61f8241ca` + PR head `fefd7c731f` (tree identical to the reviewed `1fa27ba13a`). It was built on the build server; the full ctest with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1` (`-j4`) passed 22 of 22 suites. The scripts are in `../scripts/`, and the case is a 20 mm cube.

| Case | Saved JSON | Direct vs `--save` → `--load` slice | Spiral layers |
|---|---|---|---|
| A: 3.0 configuration with a plain `spiral_vase = 1` | `spiral_vase = true`, **no** `macro_overrides` (`A-saved.json`) | toolpaths identical (G-code without `;` comment lines has the same MD5 `8a46f2f27f06…`; only the time and generated ids in comments differ) | 97 of 101 |
| B: 2.9.7 configuration with `spiral_vase = 1` (legacy import, desktop format) | `spiral_vase = false` + the `vase_mode` layer, unchanged (`B-saved.json`) | toolpaths identical (MD5 `21a9870ee14a…`) | 63 of 67 |

The toolpath MD5s are the same as in the run on `3d958113f3` before the save-path change, so the G-code did not change. Only the saved file of case A did: it no longer carries the added layer. `summary.txt` is the raw output of `rt.sh`.
