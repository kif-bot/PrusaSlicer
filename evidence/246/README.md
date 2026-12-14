# #246: the unit of a small part is chosen in one dialog, guessed by its size

Branch `epic/27-246-units`, head `876764c9f8`, on master `3eb457e631`.
Built in the project's Linux build container, `cmake --build build -j8`, `ctest -j4`.

## Red/green
`to_red.patch` puts the volume rule of the base (and of 2.9.7) back into `LengthUnit::guess(const TriangleMesh&)`: volume < 0.001 → meters, < 9 → inches.

| run | red (volume rule) | green (head) |
|---|---|---|
| `slic3r-biz-algorithms-tests "[LengthUnit]"` | 2 of 4 test cases fail, 4 of 21 assertions: the 2 mm cube and the 30 × 30 × 0.005 plate are guessed as inches; at the extents 0.1 and 2 the guess follows the volume (`red-length-unit.txt`) | 4/4, 21 assertions |
| `slic3r-shared-tests "[LengthUnit]"` | 1 of 5 test cases fails, 3 of 51 assertions: the 2 mm part is asked about and loaded as inches (`red-units-choice.txt`) | 5/5, 51 assertions |
| `slic3r-shared-tests "[FileOpen]"` | – | 60/60, 671 assertions |
| full ctest | – | 22/22, no rerun needed |

The guess tests by extent alone (no mesh) pass on red too, because the patch changes only the mesh overload.

## Screenshots (Xvfb)
- `units-dialog.png`: the dialog for `small_part.stl` (0.25 × 0.2 × 0.1), inches pre-selected. Cropped from `units-dialog-full.png`. The application ran without the test mode, which answers every dialog itself. The "Project recovery" dialog behind it comes from the previous run of the same profile, which was stopped.
- `test-mode-cancel-kept-mm.png` and `test-mode-dialog.log`: the same file in the test mode. The dialog "Units of small_part.stl" is answered with Cancel, and the part stays 0.25 × 0.20 × 0.10 mm.
