# #657: The Preset selector shows a stored preset for a text without a stored preset

Builds: Linux, Release, application under Xvfb driven by the test server of the application (`--test`).
- Before: master 93a26be07b with #696 and #701 (no change to the text tool).
- After: the head of branch `fix/657-temp-preset` (round 2 fixes) merged into master 6df3d415ee, i.e. the merge result.

`scripts/preset-label.sh <out dir> <font file> [preset name]` (with `gui.sh` and `make_project.py` of the same directory; run it from the root of the source tree with `BUILD=<build directory>`) writes a project whose text uses an installed font (DejaVu Sans) and the preset name "Shared preset", which is not stored, selects the text and presses T. The profile has the stored text presets of a new installation.

| | Preset selector |
|---|---|
| Before (`before-text-tool.png`) | MODERN, the last stored preset, although the text uses its own preset |
| After (`after-text-tool.png`) | "Shared preset", the preset of the text |

The Font selector shows "Shared preset" too, in both runs: a font file is listed under the name of its descriptor, which the generated 2.x project sets to the preset name. This is unrelated to #657.

## Unit tests

`TextDialogTests`:
- "Text dialog shows no stored preset for a text without a stored preset": the shown label for the index of no stored preset with and without the name of the text's preset; a selected stored preset which does not load (the preset of the text stays shown, no row highlighted); a selected stored preset which loads (shown and highlighted); a second one which does not load (the active stored preset stays shown); a text preset with the name of a stored preset (shown as "Custom: NORMAL", the marker in front so a clipped long name keeps it); and a stored preset.
- "Text dialog lets the mouse wheel pass a stored preset which does not load": with the mouse wheel over the selector, a step onto a preset which does not load keeps the active preset shown, and the next step reaches the preset after it.

`ComboBoxTests` "ComboBox: mouse wheel on an override label steps from the given item".

The first test uses the new argument of `TextDialog::set_presets()`, so it does not build on master; the GUI run above is the reproducer on master. The GUI script captures only the closed selector: a click of the test server on the selector did not open its list under Xvfb, so the list and the selection steps are covered by the tests above.

On the merge result: `slic3r-shared-tests "Text dialog*"` 155 assertions in 9 test cases, `"ComboBox*"` 154 assertions in 55 test cases, `"[Emboss]"` 386 assertions in 19 test cases; the full ctest passes 22/22.

PNG metadata chunks were removed from the screenshots.
