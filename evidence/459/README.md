# #459: saving presets must not change what the user sees

Fixed by PR #513 (head `cf01ea7df6`), base `138398fa5a` (master).

## Automated reproducer

The tests added by the PR, ported to the base with `reproducer/base-tests.patch`. The port uses the old
signature of the save dialog, saves nothing with the print preset (the base has no such step), and
skips the SLA printers, as saving SLA print settings on the base asserts FFF and would stop the run.

- `[SaveInvariant]` "Saving a print preset does not change the selected presets of any bundled printer":
  saves the print settings of every bundled printer at the minimum and maximum layer height of its
  system print presets and at two layer heights none of them has, and compares the selected presets
  and their values before and after the save, in memory and evaluated again from the saved files.
- `[SaveInvariant]` "A project with a layer height of no tool print preset shows its presets": a
  project of a CORE One INDX 4T, an XL 2T and an XL at 0.17 mm is stored as 3MF and opened again, then
  its presets are saved.

| | Result |
|---|---|
| Base (`before/tests.txt`) | 2 of 2 test cases fail, 333 failed checks: on the CORE One INDX, XL and XL+ at every layer height the saved print preset or the tool print presets are replaced after the save. The project test passes until the save: opening the project was already right. |
| Head (`after/tests.txt`, `after/ctest.txt`) | All pass; full ctest 17/17. |

## GUI reproducer

`reproducer/gui-save-print.sh <output-dir>` (run from the workdir root in the build environment):
exports a CORE One INDX 4T project with a layer height of 0.17 mm with the CLI, opens it in the
desktop app, opens the print settings and saves them. The app runs without the test server, which
would answer the modal save dialog without showing it.

Base: the save dialog lists the print and the four tool print presets, all selected, but they all
suggest the same name, so OK is disabled. Saving the print settings only (the tool print presets
unselected, `UNTICK="725 601 477 370"`):

| Save dialog | Print settings only | After saving |
|---|---|---|
| ![](before/gui-3-save-dialog.png) | ![](before/gui-3-save-dialog-print-only.png) | ![](before/gui-4-after-save.png) |

The saved preset "0.20mm - Copy" is not selected after the save: the system "0.20mm" print preset
and the system tool print presets are, with a layer height of 0.2 mm instead of 0.17 mm.

Head: the tool print presets which do not apply to the changed print settings are selected and
locked, with an explanation, and suggested with distinct names. They are saved with the print preset,
which stays selected with a layer height of 0.17 mm (`after/user-presets.txt`):

| Save dialog | After saving |
|---|---|
| ![](after/gui-3-save-dialog.png) | ![](after/gui-4-after-save.png) |

The material slots show "Prusament PLA" instead of "(From 3mf) Prusament PLA" after saving on both
the base and the head; the values are the same.

## Round 2 (review 513-r1)

`review-r1/`: the fixes for the findings of the first review (numbers in conditions read exactly;
saving a print preset keeps the print presets saved before), the targeted and full test results,
and a negative control: with those fixes disabled, the new tests fail (66 checks: the number tests,
the generator cases at 0.12345678901234501 mm on the CORE One INDX, XL and XL+, the test of saving a
second print preset, and the saver unit test).

## Round 3 (review 513-r2)

`review-r2/`: the fixes for the findings of the second review (the save dialog suggests copy names
no preset has yet; a user preset saved over another one gets its own ids; the preset file is written
aside, read back and only then replaced, and a failed save is reported and keeps the preset as it
was), the targeted and full test results, and a negative control: with each of these fixes disabled
on its own, the new tests fail (6, 5 and 3 checks).

## Round 4 (review 513-r3)

`review-r3/`: the fixes for the findings of the third review (a numbered name suggested by the
save dialog is never the name of another preset; a preset switch is not made when saving the
unsaved changes fails, so the changes are kept; each save writes to a file aside of its own), the
targeted and full test results, and a negative control: with each of the first two fixes disabled
on its own, the new tests fail (2 and 3 checks). The failure tests make the preset directory
read-only. The non-atomic save of a group of presets is follow-up #516.

## Round 5 (review 513-r4)

`review-r4/`: the fixes for the findings of the fourth review (a failed save of the unsaved changes
ends the preset switch as on the base, so no switch is made halfway; the file aside has a short name
of its own, so presets with long names can be saved), the targeted and full test results, and a
negative control: with each fix disabled on its own, the new tests fail (3 and 6 checks). Stopping
the switch cleanly after a failed save is follow-up #517.

## Round 6 (review 513-r5)

`review-r5/`: the fix for the findings of the fifth review (on a preset switch, a file which cannot
be opened still ends the switch as on the base, while a write failing on close, e.g. a full disk, is
reported and the switch goes on, as on the base where it went unnoticed, now with the preset file
intact; the long-name test is skipped on Windows paths that are too long), the targeted and full
test results, and a negative control (7 and 1 failed checks). The owner decided the SLA material
question: yes (comment on #459), which this PR implements.

## Round 7 (review 513-r6)

`review-r6/`: the fix for the finding of the sixth review (on a preset switch, only data which
could not be written to an opened file, e.g. on a full disk, lets the switch go on; every other save
failure, including a preset file which cannot be replaced, ends the switch as on the base), the
targeted and full test results (17/17 suites), and a negative control (6 and 1 failed checks).
