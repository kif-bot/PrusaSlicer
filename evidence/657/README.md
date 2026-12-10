# #657: The Preset selector shows a stored preset for a text without a stored preset

Builds: Linux, Release, application under Xvfb driven by the test server of the application (`--test`).
- Before: master 93a26be07b with #696 and #701 (no change to the text tool).
- After: 52245ee69d (branch `fix/657-temp-preset`) merged into master afeb085b6f, i.e. the merge result.

`scripts/preset-label.sh <out dir> <font file> [preset name]` (with `gui.sh` and `make_project.py` of the same directory; run it from the root of the source tree with `BUILD=<build directory>`) writes a project whose text uses an installed font (DejaVu Sans) and the preset name "Shared preset", which is not stored, selects the text and presses T. The profile has the stored text presets of a new installation.

| | Preset selector |
|---|---|
| Before (`before-text-tool.png`) | MODERN, the last stored preset, although the text uses its own preset |
| After (`after-text-tool.png`) | "Shared preset", the preset of the text |

The Font selector shows "Shared preset" too, in both runs: a font file is listed under the name of its descriptor, which the generated 2.x project sets to the preset name. This is unrelated to #657.

## Unit tests

`TextDialogTests` "Text dialog shows no stored preset for a text without a stored preset" checks the shown label for the index of no stored preset with and without the name of the text's preset; a selected stored preset which does not load (the preset of the text stays shown, no row highlighted); a selected stored preset which loads (shown and highlighted); a second one which does not load (the previous stored preset stays shown); a text preset with the name of a stored preset (shown as "NORMAL (custom)"); and a stored preset. The GUI script captures only the closed selector; the selection steps are covered by this test. It uses the new argument of `TextDialog::set_presets()`, so it does not build on master; the GUI run above is the reproducer on master.

`slic3r-shared-tests "[Emboss]"` passes on the merge result with 379 assertions in 18 test cases; the full ctest passes 22/22.

PNG metadata chunks were removed from the screenshots.
