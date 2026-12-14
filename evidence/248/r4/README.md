# #248 round 4: a use of a clip path, mask, pattern or marker itself stays unexpanded

Branch `epic/27-248-svg-use`, head `cf107b27a0` (round 3 was `e3243ccab2`).
Built incrementally in the project's Linux build container, `cmake --build build -j8`, `ctest -j4`.

## Red/green of the new case
The test "SVG use in a clip path, mask, pattern or marker is not expanded" (selected as `"SVG use in a clip path*"`) has a third case: a `<use>` that references the container itself.

- `red-new-test.txt`: `to_red.patch` restores the `NSVGUtils.cpp` of `e3243ccab2`. The test fails for every container (clipPath, mask, pattern, marker), with 8 of 84 assertions failed. Only the new case fails (lines 288 and 290): the use of the container is expanded, and its square is drawn as an extra shape.
- `green-new-test.txt`: head, 1/1 test case, 100 assertions.

## Green
| run | result |
|---|---|
| `[SVG]` | 18/18 test cases, 297 assertions |
| `[Emboss]` (`slic3r-shared-tests`) | 37/37, 683 assertions |
| full ctest | 22/22, no rerun needed |
