# #619: Text tool crashes on a text whose font file is missing

Builds: Linux, Release, application under Xvfb driven by the test server of the application (`--test`).
- Before: master fb466bc867 (with #616).
- After: 93c7ecd4ae (branch `epic/12-missing-font`, based on master fb466bc867).

The script is `scripts/missing-font-file.sh` (it uses `gui.sh` and `make_project.py` of the same directory). Run it from the root of the source tree with `BUILD=<build directory>`, an output directory, and the preset name of the text as arguments. It writes a project whose text uses a font file which does not exist, selects the text, presses T, selects the installed font C059 (the second item of the font list), and types " edited" into the text field. The profile has the stored text presets of a new installation.

## Preset name of a stored preset (NORMAL)

| | Before | After (`after-stored-locked.png`, `after-stored-edited.png`) |
|---|---|---|
| Text tool | the application exits after "Couldn't open .../Missing.ttf for reading" in the log | locked: text, height, depth and style disabled ("Not available"), warning icon in the text field; the Font selector is enabled |
| C059 selected, " edited" typed | - | every setting enabled, the text becomes "Text edited", the application keeps running |

## Preset name which is not stored ("Shared preset")

| | Before (`before-unmatched-text-tool.png`) | After (`after-unmatched-locked.png`, `after-unmatched-edited.png`) |
|---|---|---|
| Text tool | the dialog shows the preset NORMAL with its font Sans and every setting enabled, without a warning: the settings and the font of another preset, not of the text | locked with the warning, as above |
| C059 selected, " edited" typed | font C059, "Text edited" | font C059, "Text edited" |

The text keeps its font and mesh until the user selects a font which opens; no font is substituted automatically. As on master for any font which does not open, the locked Font selector shows the first installed font (C059) until a font is selected. 2.9.7 locked the text, height and depth in this case as well, and offered a similar font for the user to apply.

The Preset selector shows a stored preset for a text without a stored preset (MODERN or NORMAL in the screenshots); this is the pre-existing #657.

## Unit tests

`slic3r-shared-tests "[Emboss]"` passes on 93c7ecd4ae with 339 assertions in 15 test cases, including the new `TextToolTests` "A text whose font file is missing keeps its font until an other font is selected". The full ctest passes 20/20.

The first version of the fix (e70eb5facc, review round 1) substituted the font of the first preset; it was replaced by the locked state.

PNG metadata chunks were removed from the screenshots.
