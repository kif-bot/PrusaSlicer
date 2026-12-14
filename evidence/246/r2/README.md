# #246 round 2 (review r1): "apply to all" per guess, dialog nits

Branch `epic/27-246-units`, head `45835b6cbc` (round 1 was `876764c9f8`), on master `3eb457e631`.
Built incrementally in the project's Linux build container, `cmake --build build -j8`, `ctest -j4`.

## Red/green of the new test
"Apply to all does not use the unit for a file with another guess": inches with "apply to all" for a file guessed in inches, then a file guessed in meters, then another file guessed in inches.

- `red-new-test.txt`: `to_red.patch` restores the `FileLoadingLogic.cpp` of `876764c9f8` (one remembered unit). The file guessed in meters is not asked about, `questions.size()` is 1 instead of 2, and it would be scaled by 25.4. `red-units-choice.txt`: only this test case fails among the `[LengthUnit]` cases of `slic3r-shared-tests`.
- `green-new-test.txt`: head, 1/1 test case, 9 assertions.

## Green
| run | result |
|---|---|
| `slic3r-biz-algorithms-tests "[LengthUnit]"` | 4/4 test cases, 21 assertions |
| `slic3r-shared-tests "[LengthUnit]"` | 6/6, 60 assertions |
| `slic3r-shared-tests "[FileOpen]"` | 61/61, 680 assertions |
| full ctest | 22/22, no rerun needed |

## Screenshot (Xvfb)
`units-dialog.png`: the dialog with the new check box label "Apply to all remaining small files of this loading", for a 0.25 × 0.2 × 0.1 part, inches pre-selected. Fresh profile, the application without the test mode, cropped from the screen.
