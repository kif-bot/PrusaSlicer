# #465 Post-processor UI: evidence

Branch `epic/465-post-processor-ui`, head e2052b6fff, on master 6df3d415ee:

- 7c86cc214c Post-processors: Tell what kind of problem stops an entry
- 1cc211375e Post-processors: Edit an entry keeping the keys it does not know
- 5da58de938 Post-processors: Model the list editor of the entries
- 81fa47b07c Settings: Edit the lists of post-processors
- 6f387b1f56 Preview: Switch between the G-code before and after post-processing
- c41880def0 Notifications: Offer to install or disable a post-processor which cannot run
- 7da41ec256 Export: Show the progress and the warnings of the on_export entry points
- e2052b6fff Preferences: Set the limits of the post-processors

## How the screenshots were made

The real desktop application (Release build) was started headless (Xvfb, 1600x1000) with its
test server (`--test`) and a throwaway profile, with the welcome wizard skipped. Two plugin
bundles were installed into the profile's `lua` directory:

- `org.test.postprocessors` from `src/slic3r-shared/test/data/post-processors` (the bundle of
  the unit tests; it has `Edit` with the parameter `Feed rate factor`);
- `org.evidence.postprocessors` from this directory: `Check export` keeps the G-code, warns
  from `process` with the number of lines and warns from `on_export`, after a loop whose length
  is the parameter `work` so that the export runs long enough to be seen and cancelled.

A script then drove the application only through the test server (`/tree`, `/mouse`, `/key`,
`/text`, `/scroll`, `/dialogs`), with the model `cube.stl` (a 20 mm cube) on the plate, and took
a screenshot after each step. The export folder was `/tmp/evidence-465-export`. The same script
ran on the base (`before/`) and on the head (`after/`); on the base the steps which need the new
widgets cannot find them and the script goes on.

Steps:

1. Print settings → Output options → Post-processing: add `Edit`, open its parameters, set
   `Feed rate factor` to 0.5, Apply.
2. Add `Check export`, move it up, disable it, enable it again.
3. Printer settings → Custom G-code → Post-processing: add `Identity`.
4. Slice, open Preview, switch to *Before post-processing* and back to *After*.
5. Export; while `on_export` runs, the export shows its progress and can be cancelled. Export
   again and cancel it.
6. Move the `org.test.postprocessors` bundle away, Menu → Plugins → *Rescan plugins*, slice
   again: the entry of `Edit` cannot run. Press *Disable this entry* in the notification.
7. Menu → Preferences → Plugins.

## Before (master b0a255520a)

- `before/02-print-list.png`, `before/12-printer-list.png`: there is no Post-processing group in
  Output options or in Custom G-code; the lists can only be edited as text in a config file.
- `before/16-preview-after.png`: no post-processor ran (nothing could be configured), there is no
  toggle in the legend; printing time 15m 34s.
- `before/19-export-done.png`, `before/25-slice-missing.png`: the export ends without warnings;
  there is no missing-plugin notification. The local export path in the notifications was
  blacked out.
- `before/32-preferences.png`: Preferences have no Plugins page.

## After (head e2052b6fff)

Print list (Print settings → Output options → Post-processing):

- `after/02-print-list.png`: the empty list with the *Add* combo.
- `after/03-print-add-edit.png`: `Edit` added from the *Add* combo, which lists the installed
  post-processors compatible with the list.
- `after/04-params-dialog.png`, `after/05-params-factor.png`, `after/06-params-applied.png`: the
  parameters dialog (PluginDialog) of the entry; `Feed rate factor` set to 0.5 and applied. The
  settings are marked as modified (the normal dirty/save flow).
- `after/07-print-add-warn.png`, `after/08-print-move-warn-up.png`,
  `after/09-print-disable-warn.png`, `after/10-print-enable-warn.png`: `Check export` added,
  moved above `Edit`, disabled and enabled again.

Printer list (Printer settings → Custom G-code → Post-processing):

- `after/13-printer-add.png`: `Identity` added to the printer list.

Preview:

- `after/16-preview-after.png`: the legend shows the toggle *After post-processing* (the
  default); printing time 28m 15s (the feed rates are halved by `Edit`).
- `after/17-preview-before.png`: *Before post-processing*: the toolpaths, the G-code and the
  statistics of the G-code before the post-processors; printing time 15m 34s.
- `after/18-preview-after-again.png`: back to *After*.

Export:

- `after/20a-export-running.png`: the second export: "Running post-processors..." with *Cancel*
  while `on_export` runs (the notifications above it are from the first export).
- `after/19-export-done.png`: the warning of `process` (with the plugin id, the entry and the
  config key) and the *Export warnings* notification with the warning of `on_export`.
- `after/20-export-cancelled.png`: the cancelled export ends silently: no error and no file.

Missing plugin:

- `after/25-slice-missing.png`: the plate is INVALID; the error names the post-processor, the
  config entry and the key, with *See more*, *Find in marketplace* and *Disable this entry*.
- `after/26-print-list-missing.png`: the list keeps the entry and shows it as missing.
- `after/28-disable-entry.png`, `after/29-print-list-disabled.png`: *Disable this entry* disables
  the entry in the selected print settings; the plate can be sliced again.

Preferences:

- `after/33-preferences-plugins.png`: Preferences → Plugins with the four limits of the
  post-processors (-1 = default, 0 = unlimited).

## Tests (head)

- `after/ctest.txt`: the full ctest, all test executables passed.
- `after/slic3r-shared-tests.txt`: `slic3r-shared-tests
  "[PostProcessorList],[PostProcess],[PostProcessor],[export]"` (the list editor model, the
  post-processing of a plate, the export with `on_export` warnings, abort and silent cancel).
- `after/slic3r-domain-tests.txt`: `slic3r-domain-tests "[PostProcessorEntry]"` (editing an
  entry keeping unknown keys, the kinds of problems).
- `after/fff_print-PostProcessHook.txt`: `fff_print_tests "[PostProcessHook]"`.

## Round 1 of the review (head ce73a07c4e, on master b1872db96b)

- 1e0d4b7f7b Post-processors: Tell what kind of problem stops an entry
- 54991e3c62 Post-processors: Edit an entry keeping the keys it does not know
- 5444f747d0 Post-processors: Model the list editor of the entries
- 45fd84993d Settings: Edit the lists of post-processors
- 294b913f2d Preview: Switch between the G-code before and after post-processing
- 0218ba3144 Notifications: Offer to install or disable a post-processor which cannot run
- a4747abdeb Export: Show the progress and the warnings of the on_export entry points
- ce73a07c4e Preferences: Set the limits of the post-processors

The same headless setup and test server as above; only the `org.evidence.postprocessors`
bundle was installed. It now has three post-processors:

- `Check export` (`warn.lua`): `process` warns twice ("The G-code has N lines." and "The G-code
  was checked."); `on_export` warns as before.
- `Rename output` (`rename.lua`): keeps the G-code; `on_export` renames the output to
  `existing` and warns "Renamed the output to existing.".

The script (`r1/r1-results.txt` lists its checks, all PASS):

1. Add `Check export` to the print list, slice, open Preview.
2. Export to `cancelled.gcode` and press *Cancel* while `on_export` runs.
3. Create `existing.gcode` with the content `old`, add `Rename output`, slice again.
4. Export, and answer *No* to "Replace file?" (the answer is given through the test server's
   prepared dialog answers; `/dialogs` records the dialog, `r1/r1-08-decline-dialogs.json`).
5. Export again and answer *Yes* (`r1/r1-10-accept-dialogs.json`).

Screenshots:

- `r1/r1-03-two-warnings.png`: both warnings of `process` are in the notification of the plate
  (before the fix only the last one was shown).
- `r1/r1-04-export-running.png`, `r1/r1-05-export-cancelled.png`: the cancelled export ends
  silently: no *Export warnings*, no *Export finished*, no file.
- `r1/r1-08-decline-running.png`, `r1/r1-09-declined.png`: the overwrite is declined:
  `existing.gcode` keeps `old`, no other file is written, and neither *Export warnings* nor
  *Export finished* is shown.
- `r1/r1-10-accept-running.png`, `r1/r1-11-accepted.png`: the overwrite is accepted: the file
  is replaced and *Export warnings* shows the warnings of both `on_export` entry points.

Tests (head ce73a07c4e):

- `r1/ctest.txt`: the full ctest, 22/22 test executables passed.
- `r1/slic3r-shared-tests.txt`: `slic3r-shared-tests
  "[PostProcessorList],[PostProcess],[PostProcessor],[export]"`: 94 test cases, 3232 assertions
  (new: cancel after the entry points finished and before their result is applied, a declined
  and an accepted overwrite with warnings, disabling a duplicate entry, moving an invalid entry,
  the parameters dialog with defaults of the slicing and floats).
- `r1/slic3r-domain-tests.txt`: `slic3r-domain-tests "[PostProcessorEntry]"`.
- `r1/fff_print-PostProcessHook.txt`: `fff_print_tests "[PostProcessHook]"` (the entry value
  of the error payload).
- `r1/validator-tests.txt`: `IntValidator*`, `DoubleValidator*` (invalid text keeps the
  previous value; out-of-range values are clamped before narrowing).

## Round 2 of the review (head 5ee8afc158, on master e6c120dae6)

- 2ce06ffe91 Post-processors: Tell what kind of problem stops an entry
- 467294941c Post-processors: Edit an entry keeping the keys it does not know
- 69bcd6d6d8 Post-processors: Model the list editor of the entries
- 93ba80711b Settings: Edit the lists of post-processors
- cec96aa3da Preview: Switch between the G-code before and after post-processing
- 85756ad782 Notifications: Offer to install or disable a post-processor which cannot run
- 97f43e2226 Export: Show the progress and the warnings of the on_export entry points
- 5ee8afc158 Preferences: Set the limits of the post-processors

The same headless setup, with only the `org.evidence.postprocessors` bundle. Its new
post-processor `Choices` (`choices.lua`) keeps the G-code and warns with its parameters. It has
four choice parameters (`combobox`):

- `empty`: no `allowed_values` (this stopped the application on Apply before the fix);
- `typo`: a mistyped `allowed_value` key, which is the same as no choices;
- `mode`: the choices `fast` and `slow`;
- `level`: an int default `2` with the choices `"1"` and `"2"`; the slicing reads an int.

The script (`r2/r2-results.txt` lists its checks, all PASS):

1. Add `Choices` to the print list (`r2/r2-01-print-add-choices.png`).
2. Open its parameters (`r2/r2-02-params-dialog.png`): the dialog shows `Mode` as a labelled
   choice and `Level` as a number; the two choices without choices are left out.
3. Apply unchanged (`r2/r2-03-applied-unchanged.png`): the application keeps running.
4. Open the parameters again, choose `slow` and apply (`r2/r2-05-mode-slow.png`,
   `r2/r2-06-applied-slow.png`).
5. Slice (`r2/r2-08-sliced.png`): the warning of `process` reads "Mode slow, level 2, choice a.":
   the chosen mode, and the default of the choice left out of the dialog.

Tests (head 5ee8afc158):

- `r2/ctest.txt`: the full ctest, 22/22 test executables passed.
- `r2/slic3r-shared-tests.txt`: `slic3r-shared-tests
  "[PostProcessorList],[PostProcess],[PostProcessor],[export],[AppConfig]"` (new: a choice
  without choices is left out and keeps its configured value; the limits keep their value for a
  text which is not a number; an export is no longer pending once it is cancelled).
- `r2/validator-tests.txt`: `IntValidator*`, `DoubleValidator*` (new: an integer field without
  the option still shows 0 for an empty text).
- `r2/slic3r-domain-tests.txt`: `slic3r-domain-tests "[PostProcessorEntry]"`.
- `r2/fff_print-PostProcessHook.txt`: `fff_print_tests "[PostProcessHook]"`.

## Round 3 of the review (head 817892c8ca, on master 03a39a4f18)

The round 2 commits rebased onto master 03a39a4f18, plus:

- 817892c8ca Post-processors: Keep a parameter an entry cannot store as configured

Two more post-processors in the `org.evidence.postprocessors` bundle:

- `Unit` (`unit.lua`): a choice `unit` with `plain` and `"\176C"`, which is "°C" as a plugin file
  saved in Latin-1 has it (the single byte 0xB0, not UTF-8), and a float `ratio` (default 0.5). It
  warns with both values.
- `Space in id` (`space.lua`): its id `with space` cannot be stored in an entry.

The script (`r3/r3-results.txt` lists its checks, all PASS):

1. Open the print list (`r3/r3-01-print-list.png`). The *Add* combo offers `Check export`,
   `Choices`, `Rename output` and `Unit`, not `Space in id` (`r3/r3-01-add-items.json`).
2. Add `Unit`, open its parameters, choose the second choice (shown as `?C`,
   `r3/r3-04-not-utf8-chosen.png`) and type `0/0` into `Ratio` (shown as `-nan`,
   `r3/r3-05-ratio-0-0.png`).
3. Apply (`r3/r3-06-applied.png`): the application keeps running (before the fix it stopped with
   `json type_error.316`), and the entry stays valid with its configured values.
4. Open the parameters again, set `Ratio` to 0.25 and apply (`r3/r3-09-applied.png`): the entry
   can still be edited.
5. Slice (`r3/r3-11-sliced.png`): the warning of `process` reads "Unit plain, ratio 0.25.".

Tests (head 817892c8ca):

- `r3/ctest.txt`: the full ctest, 22/22 test executables passed.
- `r3/slic3r-domain-tests.txt`: `slic3r-domain-tests "[PostProcessorEntry]"` (new: an entry
  stores only UTF-8 texts and names and finite numbers; an edit to such a value is refused without
  throwing).
- `r3/slic3r-shared-tests.txt`: `slic3r-shared-tests
  "[PostProcessorList],[PostProcess],[PostProcessor],[export],[AppConfig]"` (new: the dialog keeps
  the configured value for a text which is not UTF-8 and for NaN or infinity; adding a
  post-processor with an invalid id or version changes nothing).
- `r3/validator-tests.txt`, `r3/fff_print-PostProcessHook.txt`: unchanged suites, passed.
