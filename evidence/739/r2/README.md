# Evidence r2: review r2 of #892 (F-1, F-2, F-3)

Two commits on `eecd972c5d`:

| Commit | Item | What |
|---|---|---|
| `6e69b083f4` | F-1 (#739) | The CLI arrange reporter names an object out of the range, using `on_sequential_arrange_object_out_of_range()` and the desktop text `sequential_arrange_out_of_range_text()`. A CLI test slices an STL whose mesh lies 2195–2205 mm from its origin. The test comment that called such a mesh unreachable is corrected |
| `d6e4bd93d6` | F-3, F-2 (#835, #739) | Every shift sweep requires `band > 0`. The comment of the pinned arrange without rotations now says it pins the deterministic Z3 placement and that ObjectOutOfRange is also allowed |

Production change: `ProcessTransform.cpp` +16 lines. Tests: +52/−7.

## Correction of round r1

Round r1 said the CLI never runs the sequential arrange on a mesh beyond `coord_t`, because non-3MF meshes are centred when loaded. That is wrong. The CLI adds default instances when it loads a file, so the centring of objects without instances never applies; an STL keeps its mesh coordinates. With `--complete-objects`, such an STL reaches `sequential_arrange_input()` and the arrange fails with exit code 4. Before this round the message was the generic one, without the object name. The 3MF half was right: a loaded 3MF implies `--dont-arrange`. `r1/README.md` is corrected. The message of `eecd972c5d` cannot be changed without rewriting history; the message of `6e69b083f4` records the correction.

## How it was run

- "before" is master `a7338c879c` plus the test files of the branch at `d6e4bd93d6`, without the fixes.
- "after" is the head, `d6e4bd93d6`.
- Both are Release builds in `build`.

## Results

| Test (log) | Before | After |
|---|---|---|
| `F1-cli-arrange`: STL `far.stl` (mesh 2195–2205 mm from origin) and `near.stl`, `--merge --complete-objects`, G-code export; with and without `--fail-on-sequential-collision` | FAILED: exit 4 and nothing written (6 assertions pass), but the text is the generic "One of the objects with the extruder and gantry, ..." without the name (2 failed, one per section) | passed (8 assertions): "Error: far.stl with the extruder and gantry, or its position relative to the origin of its mesh, exceeds the coordinate range of the arrange for sequential print.", exit 4, nothing written; 3.8 s |
| `S1-whole-test`: `band > 0` now required in all three sweeps | FAILED (21 steps differ, as in r1) | passed (3422 assertions); bands 2 / 14 / 5; 1.8 s |
| `far-rotated-pin`: comment only | 1 failed (the pre-existing rotation assertion, as in r1) | passed (108 assertions) |
| `N4-cli-check`: unchanged test, comment corrected | FAILED (as in r1) | passed (24 assertions) |

Full ctest of the head, `-j4`: 22 of 22 suites passed (`after/ctest-summary.log`).
