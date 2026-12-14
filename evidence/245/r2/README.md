# #245 round 2: complete painting trees only, wording, tests

Branch `epic/27-245-bambu-painting`, head `219f356368` (round 1 was `b9a1a0cb74`, base `3eb457e631`).
Built in the project's Linux build container, `cmake --build build -j8`, `ctest -j4`.

## Red run (`run1/red-*`)
`to_red.patch` turns `is_valid_triangle_painting()` back into the round-1 check: digits only, no tree walk.
With it, the new test "3MF triangle painting which is no complete split tree is loaded unpainted" aborts on `paint_color="C"`.
The release `ASSERT` in `TriangleSplittingData::update_used_states()` fires (`nibble_idx + 3 < data_bitstream.size()`, 11 vs 8) and the test exits with code 134 (`run1/red-invalid.txt`).

## Green, run 1 (`run1/`)
- `[3mf]`: passed.
- `[Painting]`, `[GeometryOnly3mf]`, `[FileOpen]`: one failure each. All three are the same new test, "…told about with the printer of the bed". It looked for a multi-tool XL printer, and the test bundle has printer presets of CORE One only.
- ctest: `slic3r-shared-tests` failed on that same test.

## Green, run 2 (`run2/`)
Commit `219f356368` changes that test so that the printer of the bed differs from the default one by its virtual extruders.

| run | result |
|---|---|
| `[Painting]` | 10/10 test cases, 639 assertions |
| `[3mf]` | 24/24, 746 assertions |
| `[GeometryOnly3mf]` | 18/18, 334 assertions |
| `[FileOpen]` | 58/58, 745 assertions |
| full ctest | 22/22 |
