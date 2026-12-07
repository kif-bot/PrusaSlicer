# #598: Text tool locks its settings for a font file

Builds: Linux, Release, application under Xvfb driven by the test server of the application (`--test`).
- Before: the text tool code of master (commit 853175a7ba, based on master 08e14b500e, which changes only job threads and tests).
- After: commit a279288125 (branch `epic/12-file-font`, based on master 08e14b500e), or the same text tool code on master e508c22b29 where noted.

The scripts are in `scripts/`. Run them from the root of the source tree with `BUILD=<build directory>` and an output directory as the argument. `gui.sh` starts the application with a fresh profile, `make_project.py` writes the project.

## New text on an empty bed, no installed font (the reported case)

`scripts/empty-bed-no-font.sh` uses a fontconfig configuration without font directories (`fc-list` lists 0 fonts), presses T on the empty bed, and types " edited" into the text field. The font list of the application still has alias names such as "Monospace", but none of them opens. The text is created with the font file shipped with the application.

| | Before (`empty-bed-before.png`) | After (`empty-bed-after.png`) |
|---|---|---|
| Text tool | font "Monospace", style "Not available"; text field, height, depth and advanced settings disabled | font "Default font", style "Regular", every setting enabled |
| Typing into the text field | nothing is entered, the text stays "Embossed text" | the text becomes "Embossed text edited" in the field and in the 3D view |

A font list that is really empty (no item at all) is covered by the unit test "Text dialog edits a text with an open font file without an installed font".

## Imported text with a font file, no installed font

`scripts/no-installed-font.sh` runs `scripts/surface-without-part.sh` with the same fontconfig configuration. It loads a 2.x 3MF with a text part whose font is the shipped font file (`font_descriptor_type="file_name"`), opens the text tool, and types " edited". After: the text tool code of commit f259eeb821, the same as a279288125 for this case.

| | Before (`no-installed-font-before.png`) | After (`no-installed-font-after.png`) |
|---|---|---|
| Text tool | font "Monospace", style "Not available", settings disabled | font NORMAL (the name stored in the project), style "Regular", every setting enabled |
| Typing into the text field | nothing is entered | the text becomes "Text edited" |

The first run with the installed fonts of the system (`before-text-tool.png` on master 1232c88ca7, `after-edited.png` on be4f17e0ae, the first version of the fix) shows the same: C059 and "Not available" before, NORMAL and "Regular" after.

## Font file removed, then selected again (after only)

`scripts/reselect-missing-font.sh` loads the project with its font file in the output directory, selects the installed font C059 (`reselect-1-installed-font.png`), removes the font file, and selects the font file (NORMAL, the first item) again (`reselect-2-font-list.png`). Master never lists the font file, so this path exists only with the fix.

Result (`reselect-3-font-file-gone-edited.png`): the text tool keeps C059 with every setting enabled and shows a warning, and typing " edited" makes the text "Text edited".

## Unit tests

`slic3r-shared-tests "[Emboss]"` passes with 122 assertions in 7 test cases on a279288125, including the new `TextDialogTests.cpp`. The full ctest passes 20/20.

PNG metadata chunks were removed from the screenshots.
