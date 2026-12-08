# #619: Text tool crashes on a text whose font file is missing

Builds: Linux, Release, application under Xvfb driven by the test server of the application (`--test`).
- Before: master fb466bc867 (with #616).
- After: 7432ae4f9d (branch `epic/12-missing-font`, based on master fb466bc867), the head of review round 3. The round 4 head 258ce30296 changes only the case of a text whose font opens while the stored preset of its name does not; the runs below do not use that case, and it is covered by a unit test.
- Curved surface, before: 93c7ecd4ae, the head of review round 2, which did not create the per-glyph lines on the first update.

The script is `scripts/missing-font-file.sh` (it uses `gui.sh` and `make_project.py` of the same directory). Run it from the root of the source tree with `BUILD=<build directory>`, an output directory, and the preset name of the text as arguments. It writes a project whose text uses a font file which does not exist, selects the text, presses T, selects the installed font C059 (the second item of the font list), and types " edited" into the text field. The profile has the stored text presets of a new installation.

## Preset name of a stored preset (NORMAL)

| | Before | After (`after-stored-locked.png`, `after-stored-edited.png`) |
|---|---|---|
| Text tool | the application exits after "Couldn't open .../Missing.ttf for reading" in the log (`before-stored-crash.txt`) | locked: text, height, depth and style disabled ("Not available"), warning icon in the text field; the Font selector is enabled |
| C059 selected, " edited" typed | - | every setting enabled, the text becomes "Text edited", the application keeps running |

## Preset name which is not stored ("Shared preset")

| | Before (`before-unmatched-text-tool.png`) | After (`after-unmatched-locked.png`, `after-unmatched-edited.png`) |
|---|---|---|
| Text tool | the dialog shows the preset NORMAL with its font Sans and every setting enabled, without a warning: the settings and the font of another preset, not of the text | locked with the warning, as above |
| C059 selected, " edited" typed | font C059, "Text edited" | font C059, "Text edited" |

The text keeps its font and mesh until the user selects a font which opens; no font is substituted automatically. As on master for any font which does not open, the locked Font selector shows the first installed font (C059) until a font is selected. 2.9.7 locked the text, height and depth in this case as well, and offered a similar font for the user to apply.

No stored preset is active for the text in either case, also when the stored preset NORMAL opens. The Preset selector shows a stored preset (MODERN, the last row) for a text without a stored preset; this is the pre-existing #657.

## Per-glyph text on a curved surface

`scripts/curved-per-glyph.sh <out dir> <font file>` writes a project with a cylinder lying on the bed and a per-glyph text "Curved" across its axis, 8 mm high and 2 mm deep, using the surface. It selects the text, shows the front view along the axis of the cylinder, presses T and selects the installed font C059. The text mesh of the project is a placeholder box until the first update. The screenshots are cut to the cylinder.

| | Font file of the text | Result of the first update after C059 is selected |
|---|---|---|
| `before-curved.png` | missing | one projection direction: the glyphs are extruded vertically over the cylinder |
| `after-curved.png` | missing | each glyph is placed along the normal of the cylinder |
| `control-curved.png` | an installed font (DejaVu Sans), so the font opens and the per-glyph lines exist | the same as after |

The generated project places the text on the underside of the cylinder for a font which opens; this is the same for the control and comes from the generated placement, not from this fix.

## Unit tests

`slic3r-shared-tests "[Emboss]"` passes on 258ce30296 with 359 assertions in 16 test cases, including the new `TextToolTests` "A text whose font file is missing keeps its font until another font is selected", with a section for a preset name which is not stored and one for the name of a stored preset whose font opens. The full ctest passes 20/20.

`TextToolTests` "A text whose font opens keeps its font when the stored preset of its name does not open" fails on 7432ae4f9d: `load_text_preset()` returned false, so the text tool warned, did not create the per-glyph lines, and an edit of e.g. the depth updated the mesh with one projection direction. It passes on 258ce30296.

The first version of the fix (e70eb5facc, review round 1) substituted the font of the first preset; it was replaced by the locked state. Review round 2 (93c7ecd4ae) kept the stored preset of the same name active when its font opened, and did not create the per-glyph lines on the first update after a font was selected.

PNG metadata chunks were removed from the screenshots.
