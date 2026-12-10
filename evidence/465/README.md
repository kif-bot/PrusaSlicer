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
