# #223: a disabled filament override is enabled again after saving

Fixed on branch `epic/24-223-disabled-override-saved` (PR #861), based on master `c951518897`:
- `bc118b9672` "Preset: Keep a disabled override disabled after saving a preset";
- `05d6165b88` "Preset: Leave the overrides kept out of a save out of its nil values" (review round 1, see
  below).

## Reproducer

Catch2 tests in `src/slic3r-shared/test/Slic3r/Biz/Preset/PresetInteractorTests.cpp`, run as
`slic3r-shared-tests "A disabled override*"`, on the bundled Prusa profiles:

1. **A disabled override of a material preset stays disabled after saving.** Prusa XL 0.4 with
   `Prusament PLA @XL 0.4`, whose system preset enables the filament override
   `retract_length_toolchange`. The test does the following:
   - it disables that override;
   - as control cases, it enables an override which the system preset does not enable, and enables
     and disables again another one (which already worked, like ASA in the report);
   - it saves the material preset as a user preset.

   Each override is then checked in the selected preset after saving, and in the preset as
   evaluated from the saved file. The whole configuration must also equal the one before saving.
2. **A disabled override of an SLA material preset stays disabled after saving for another layer
   height.** On an SL1S, the test picks a material whose system preset for the layer height enables
   an override (`support_head_width` of `Liqcreate Premium Model @SL1S 0.025`). It disables the
   override and sets a layer height for which no system material preset exists (0.04 mm). Then it
   saves the print preset together with the material preset. The saved material inherits from its
   system preset unconditionally, as that preset is not evaluated for 0.04 mm. The same checks
   apply.

## Results

- `before/reproducer.txt`: the base commit with only the tests added. Both tests fail after saving
  (8 of 29 assertions): the disabled override is enabled again. The control cases pass.
- `after/reproducer.txt`: the fix. All 29 assertions pass.
- `before/importer-tests.txt`, `after/importer-tests.txt`: the 2.x preset importer tests
  (`[legacy_preset_import]`) pass before and after. The importer's own copy of the rule
  was removed, as the saver now covers it.
- `after/ctest-summary.txt`: the full test suite on the fix, 22/22 passed.

## Cause and fix

An override is disabled by removing it from the used overrides; the item keeps its value. Saving
against the system preset diffs the overrides symmetrically, so an override the system preset
enables and the user disabled is in the diff, and its value was stored. Loading enables an override
for any stored value. The saver now stores a nil value for such an override: nil replaces the
inherited value and does not enable the override (the 2.x importer already wrote nil for this case).

## Review round 1 (`round1/`, head `05d6165b88`)

- **The omit set in the fallback.** The nil values of the unconditional-inherits fallback were
  stored also for an override kept out of the save in the unsaved changes dialog. They are now
  stored by `IO::store_disabled_system_overrides()`, which leaves out the omitted items.
  - New test in `PresetSaverTests.cpp`: "A preset inheriting from a system preset which is not
    evaluated keeps its overrides disabled". It covers a disabled override set by a system variant
    (nil), an enabled override (kept), an omitted override, one only a user preset sets, and one
    no preset sets (none stored).
- **Saving a saved preset again.** New PresetInteractor test "A disabled override of a saved
  material preset stays disabled until it is enabled again":
  1. save the XL PLA material with the override disabled;
  2. save it again unchanged: it stays disabled;
  3. enable the override with the system value and save: it is stored enabled with that value.
  
  Each step is checked as selected and as evaluated from the saved file.
- **Runs.** `job.sh` builds the head with the omit filter removed, which is the behaviour of
  `bc118b9672`, then restores it.
  - `round1/without-omit-filter/saver-tests.txt`: the new saver test fails (2 assertions, the
    omitted override gets a nil).
  - `round1/without-omit-filter/interactor-tests.txt`: the interactor tests pass. The re-save test
    pins behaviour `bc118b9672` already has.
  - `round1/after/`: on the head, the saver tests (63 assertions), the three interactor tests (57)
    and the importer tests (1151) pass, and the full ctest passes 22/22.
