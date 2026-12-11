# #217: filament favorites are stored per nozzle variant

Fixed on branch `epic/24-217-material-favorites-root-id`, based on master `dd20c77d4b`:
- `4a034ef4c6` "Preset: Keep a material favorite across nozzle variants";
- `c456b7864c` "Preset: Store a favorite material of an earlier version by its root id".

## Reproducer

Catch2 tests, run one by one as `slic3r-shared-tests "<name>"` from `src/slic3r-shared`. They use
the test preset bundle in `src/slic3r-shared/test/data/presets`. That bundle has the CORE One with a
0.4 HF and with a 0.6 HF nozzle, and Prusament PLA with a variant for each of them.

1. "A favorite material stays a favorite when the nozzle changes" (`PresetInteractorTests.cpp`). It
   selects the CORE One 0.4 HF and stars Prusament PLA, as the star in the material selection dialog
   does. Then it switches to the CORE One 0.6 HF and expects Prusament PLA to still be a favorite,
   stored as `Prusament PLA`.
2. "A favorite material of an earlier version is stored by its root id" (`PresetInteractorTests.cpp`).
   The ids of the CORE One 0.4 and HF0.4 variants of Prusament PLA map to its root id. A stored
   HF0.4 variant id (the kind of value in the report) becomes `Prusament PLA`, and an unknown id is
   kept.
3. "A favorite user material stays a favorite after the presets are loaded again"
   (`PresetInteractorTests.cpp`). It saves a user material and stars it, then loads the presets
   again: the user material keeps its root id and its star.
4. "AppSettingsAdvanced: a favorite material variant of an earlier version becomes its root"
   (`AppSettingsAdvancedTests.cpp`). The mapping unit: two variants of one root collapse into it,
   and an existing root and an unknown id stay.

## Results

- `before/reproducer.txt`: master `dd20c77d4b` with the tests added. Master has no
  `PresetItem::root_id` and no mapping, so the tests are built with the key master uses,
  `PresetItem::id`, and without the mapping step. `before/tests-adapted-to-master.diff` shows the
  exact difference from the tests on the branch.
  - Test 1 fails: the stored favorite is `8au3ClJGTQ27ArVbVNVF6Q`, the id of
    "Prusament PLA @COREONE HF0.4", and it is not a favorite with the 0.6 HF nozzle. This is the
    report.
  - Tests 2 and 4 fail: the stored variant ids stay.
  - Test 3 passes: the id of a user preset is already its root id, so user presets were not
    affected.
- `after/reproducer.txt`: the branch head. All four tests pass.
- `after/preset-tests.txt`: all `[preset]` tests on the head pass.
- `after/ctest-summary.txt`: the full test suite on the head, 22 of 22 passed.
