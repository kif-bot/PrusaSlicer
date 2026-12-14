# #248 round 3: uses in clip paths, masks, patterns and markers stay unexpanded

Branch `epic/27-248-svg-use`, head `e3243ccab2` (round 2 was `8ccee5aa7a`).
Built in the project's Linux build container, `cmake --build build -j8`, `ctest -j4`.

## Red/green of the new test
"SVG use in a clip path, mask, pattern or marker is not expanded". Its name has commas, so it is selected as `"SVG use in a clip path*"`. Catch2 splits a test spec at commas, so a first run by the full name matched no test.

- `red-new-test.txt`: `to_red.patch` restores the `NSVGUtils.cpp` of `8ccee5aa7a`. The test fails for every container (clipPath, mask, pattern, marker), with 8 of 12 assertions failed. The use in the container is expanded, and its square is drawn as an extra shape.
- `green-new-test.txt`: head, 1/1 test case, 72 assertions.

## Green
| run | result |
|---|---|
| `[SVG]` | 18/18 test cases, 269 assertions |
| `[Emboss]` (`slic3r-shared-tests`) | 37/37, 655 assertions |
| `test_emboss` (`libslic3r_tests`) | 13/13, 67 assertions |
| SVG import tests (FileOpeningInteractor, ArchiveExtraction, ProjectSave) | 39/39, 417 assertions |
| full ctest | 22/22, no rerun needed |
