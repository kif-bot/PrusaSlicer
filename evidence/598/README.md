# #598: Text tool locks its settings for a font file

Builds: Linux, Release, application under Xvfb driven by the test server of the application (`--test`).
- Before: the text tool code of master (commit 853175a7ba, based on master 08e14b500e, which changes job threads, SLA code, legacy preset data and tests, but not the text tool or the font manager).
- After: commit 7dca2ccdd1 (branch `epic/12-file-font`, based on master 0e9514e731), or an earlier version of the fix where noted. 7dca2ccdd1 differs from 82b4c06887 only in the font Revert target of a text without a stored preset, in the face of a font collection after a font change, in the glyph cache of texts with the same font, and in tests. The GUI runs of the Revert target were made on b1b9dc4f68, which has the same text tool and dialog code.

The scripts are in `scripts/`. Run them from the root of the source tree with `BUILD=<build directory>` and an output directory as the argument. `gui.sh` starts the application with a fresh profile, `make_project.py` writes the project.

## New text on an empty bed, no installed font (the reported case)

`scripts/empty-bed-no-font.sh` uses a fontconfig configuration without font directories (`fc-list` lists 0 fonts), presses T on the empty bed, and types " edited" into the text field. The font list of the application still has alias names such as "Monospace", but none of them opens. The text is created with the font file shipped with the application.

| | Before (`empty-bed-before.png`) | After (`empty-bed-after.png`) |
|---|---|---|
| Text tool | font "Monospace", style "Not available"; text field, height, depth and advanced settings disabled | font "Default font", style "Regular", every setting enabled |
| Typing into the text field | nothing is entered, the text stays "Embossed text" | the text becomes "Embossed text edited" in the field and in the 3D view |

The after run used a279288125, which has the same code for this case as 82b4c06887. A font list that is really empty (no item at all) is covered by the unit test "Text dialog edits a text with an open font file without an installed font".

## Imported text with a font file, no installed font

`scripts/no-installed-font.sh` runs `scripts/surface-without-part.sh` with the same fontconfig configuration. It loads a 2.x 3MF with a text part whose font is the shipped font file (`font_descriptor_type="file_name"`), opens the text tool, and types " edited". After: the text tool code of commit f259eeb821, the same as a279288125 for this case.

| | Before (`no-installed-font-before.png`) | After (`no-installed-font-after.png`) |
|---|---|---|
| Text tool | font "Monospace", style "Not available", settings disabled | font NORMAL (the name stored in the project), style "Regular", every setting enabled |
| Typing into the text field | nothing is entered | the text becomes "Text edited" |

The first run with the installed fonts of the system (`before-text-tool.png` on master 1232c88ca7, `after-edited.png` on be4f17e0ae, the first version of the fix) shows the same: C059 and "Not available" before, NORMAL and "Regular" after.

## Font file removed, then selected again (after only)

`scripts/reselect-missing-font.sh` loads the project with its font file in the output directory, selects the installed font C059 (`reselect-1-installed-font.png`), removes the font file, and selects the font file (NORMAL, the first item) again (`reselect-2-font-list.png`). Master never lists the font file, so this path exists only with the fix.

Result on 82b4c06887 (`reselect-3-font-file-gone-edited.png`): the text tool keeps C059 with every setting enabled, and typing " edited" makes the text "Text edited".

## Open font file removed, then a font which does not open selected (after only)

`scripts/moved-font-no-installed-font.sh`: no installed font (fontconfig lists none), the project font file is open in the text tool and then removed, and the second item of the font list (a name of the application font list which does not open) is selected (`moved-1-font-list.png`).

Result on 82b4c06887 (`moved-2-font-kept-edited.png`): the text tool keeps the open font NORMAL with every setting enabled, and typing " edited" makes the text "Text edited" in the field, in the object list and in the 3D view.

## Text whose preset name is not stored (review rounds 4 to 6)

`scripts/unique-preset-name.sh` loads a project whose text uses a font file and the preset name "Shared preset", which is not one of the stored presets, selects the text and presses T. The active stored preset is MODERN with an installed font.

| | 82b4c06887 (`unique-preset-before.png`) | 75d50ef89b to b1b9dc4f68 (`unique-preset-after.png`) |
|---|---|---|
| Font row | "Shared preset" with a Revert button, which would replace the font of the text with the font of MODERN | "Shared preset" without a Revert button |

The script then selects the installed font C059 and waits for the update of the mesh.

| | 75d50ef89b (`unique-preset-changed-before.png`) | 33c91cc31a and b1b9dc4f68 (`unique-preset-changed-after.png`, `unique-preset-reverted-after.png`) |
|---|---|---|
| After the mesh update | C059, no Revert button: the update of the mesh made C059 the font to revert to | C059 with a Revert button |
| Revert of the font | not offered | selects "Shared preset" again |

Before Revert, the script opens a new project tab (`unique-preset-new-project.png`) and selects the tab of the text again, with the text tool still open.

| | 33c91cc31a (`unique-preset-returned-before.png`) | b1b9dc4f68 (`unique-preset-returned-after.png`) |
|---|---|---|
| Back in the project of the text | C059, no Revert button | C059 with a Revert button, which selects "Shared preset" again |

Master does not show this button either, because it disables the Font row for this text. The unit test "Text dialog reverts a text without a stored preset to its own font" checks the Revert target in the dialog. The text tool sets it when a text is selected and keeps it for the project, so neither the update of the mesh nor a return to the project changes it. "Text dialog keeps the font to revert to of a text without a stored preset" checks that a font file to revert to is listed again after the fonts are listed again.

## Face of a font collection and glyph cache (review rounds 6 to 9)

A 2.x text can use a face other than the first of a font collection (`collection="1"`). The text keeps its face when another font is selected; a font without that face is embossed with its first face (`get_font_index()` in `Emboss.cpp`), so Revert to the collection embosses the original face again.

`TextToolTests` "A text keeps the face of its font collection after a change of the font" uses the second face of the shipped NotoSansCJK collection and two letters whose shapes differ between the first and the second face (U+8FD4, U+9AA8). It checks that a font which does not open keeps the face, that a font with one face embosses with its face, and that after selecting the collection again the face is 1 and the shapes are those of the second face. No GUI run.

| | b1b9dc4f68 code (round 6: the face was cleared on a font change) | 649386c65f to 7dca2ccdd1 |
|---|---|---|
| The test | fails: the face is empty after the switch back, and the shapes are those of the first face | passes |

The glyph cache of a font file is shared by the texts with that file, and glyphs are cached by letter. The cache is now replaced when the active text has other glyph settings: face, size, boldness, character gap or skew. `TextToolTests` "Texts with the same font and different glyph settings keep their glyphs" loads a text, a second text with another face (section 1) or another skew (section 2), and the first one again, with the cache of the preset manager, and compares the shapes with those of a cache of their own.

| | 649386c65f code (round 7) | fe97ff2ab0 code (round 8: only the face) | 7dca2ccdd1 |
|---|---|---|---|
| Another face | fails: the second text gets the cached shapes of the first face | passes | passes |
| Another skew | fails | fails: the second text gets the cached upright shapes | passes |

## A project font file which is already missing (#618, #619)

`scripts/missing-font-file.sh` loads the project with a font file which does not exist, selects the text and presses T. The application exits on master and with this fix alike, before the text tool shows the locked state. This is the pre-existing failed preset load of #619, which is fixed separately, so the locked state of #618 can not be shown in the application with this branch. The unit test "Text dialog locks a text whose font can not be opened" checks that the font selector stays enabled while the other settings are locked, with installed fonts, after the font was open, and without an installed font.

## Unit tests

`slic3r-shared-tests "[Emboss]"` passes on 7dca2ccdd1 with 329 assertions in 14 test cases (the surface workflow tests of #613 are included), including the new `TextDialogTests.cpp` and "A font which does not open keeps the open font of the text". The full ctest passes 20/20.

PNG metadata chunks were removed from the screenshots.
