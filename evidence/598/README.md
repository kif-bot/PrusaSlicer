# #598: Text tool locks its settings for a font file

Builds: Linux, Release, application under Xvfb driven by the test server of the application.

The project is written by `scripts/make_project.py`. It is a 2.x 3MF with a text part whose font is the font file shipped with the application (`font_descriptor_type="file_name"`), and a box modifier. `scripts/surface-without-part.sh` loads it, selects the text, opens the text tool with T, and types " edited" into the text field. `scripts/gui.sh` starts the application.

## No installed font (the reported case)

`scripts/no-installed-font.sh` runs the same steps with a fontconfig configuration that has no font directory. `fc-list` lists 0 fonts.
- Before: commit 4d54ec77d2. The text tool code is the same as on master e508c22b29.
- After: commit f259eeb821 (branch `epic/12-file-font`).

| | Before (`no-installed-font-before.png`) | After (`no-installed-font-after.png`) |
|---|---|---|
| Text tool | font shows "Monospace", which is not the font of the text; style "Not available"; text field empty; height, depth and advanced settings disabled | font shows the name stored in the project (NORMAL), style "Regular", every setting enabled |
| Typing into the text field | nothing is entered | the text becomes "Text edited" in the field, in the object list and in the 3D view |

## Installed fonts

The earlier run with the installed fonts of the system:
- Before: master 1232c88ca7, with the same text tool code as master e508c22b29.
- After: commit be4f17e0ae, the first version of the fix.

| | Before (`before-text-tool.png`) | After (`after-edited.png`) |
|---|---|---|
| Text tool | font shows the first installed font (C059), style "Not available", settings disabled | font NORMAL, style "Regular", every setting enabled |
| Typing into the text field | the text stays "Text" | the text becomes "Text edited" |

## Unit tests

`slic3r-shared-tests "[Emboss]"` passes with 112 assertions in 7 test cases on f259eeb821, including the new `TextDialogTests.cpp`. The full ctest passes 20/20. A font that cannot be opened stays locked ("Text dialog locks a text whose font can not be opened").

PNG metadata chunks were removed from the screenshots.
