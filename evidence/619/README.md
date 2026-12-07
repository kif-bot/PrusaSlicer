# #619: Text tool crashes on a text whose font file is missing

Builds: Linux, Release, application under Xvfb driven by the test server of the application (`--test`).
- Before: master fb466bc867 (with #616).
- After: e70eb5facc (branch `epic/12-missing-font`, based on master fb466bc867).

The script is `scripts/missing-font-file.sh` (it uses `gui.sh` and `make_project.py` of the same directory). Run it from the root of the source tree with `BUILD=<build directory>`, an output directory, and the preset name of the text as arguments. It writes a project whose text uses a font file which does not exist, selects the text, presses T, selects the installed font C059, and types " edited" into the text field. The profile has the stored text presets of a new installation.

## Preset name of a stored preset (NORMAL)

| | Before | After (`after-stored-text-tool.png`, `after-stored-edited.png`) |
|---|---|---|
| Text tool | the application exits after "Couldn't open .../Missing.ttf for reading" in the log | font "Sans" (the font of the first preset), style "Regular", warning icon in the text field, every setting enabled |
| C059 selected, " edited" typed | - | font C059, the text becomes "Text edited", the application keeps running |

## Preset name which is not stored ("Shared preset")

| | Before (`before-unmatched-text-tool.png`) | After (`after-unmatched-text-tool.png`, `after-unmatched-edited.png`) |
|---|---|---|
| Text tool | the dialog shows the preset NORMAL with its font Sans, without a warning: the settings of another preset, not of the text | font "Sans", warning icon, the settings of the text |
| C059 selected, " edited" typed | font C059, "Text edited" | font C059, "Text edited" |

2.9.7 did not crash here: it opened a similar or the default font instead of the missing one. The fix does the same with the font of the first preset whose font opens.

## Unit tests

`slic3r-shared-tests "[Emboss]"` passes on e70eb5facc with 336 assertions in 15 test cases, including the new `TextToolTests` "A text whose font file is missing gets the font of the first preset". The full ctest passes 20/20.

PNG metadata chunks were removed from the screenshots.
