# #217 review round 1

Branch head `90ace40e9f`, three new commits on `c456b7864c`:
- `9641fe1cab` "Preset: Leave a material without a root id out of the favorite migration";
- `76f4bff453` "Preset: Test the favorite migration of a user material";
- `90ace40e9f` "Preset: Migrate the favorite materials also after presets are installed".

## Correction to the round 0 README

The round 0 README says the id of a user preset is already its root id. That is not right. A saved
user material has a root id and a variant id that differ (two uuids), and its item is the variant.
An earlier version therefore starred a user material by the variant id. The round 0 user test
passed on master only because both ids stay the same when the presets are loaded again. The new
test "A favorite user material of an earlier version is stored by its root id" covers the
migration of such a star.

## Reproducer

- "A material preset without a root id keeps the favorites of its variants"
  (`PresetInteractorTests.cpp`). It uses a hand-built bundle with a root that has an id (with a
  variant and a nested variant) and a root without an id (with one variant). Only the variants of
  the first root may be mapped, and a star on the variant of the second must keep its id.

## Results

- `before/reproducer.txt`: the head with only the check that skips a root without an id removed.
  The mapping has a third entry, the variant of the root without an id mapped to the empty id. The
  migration turns its star into `""`, so the star is lost.
- `after/reproducer.txt`: the head. The new tests and the four tests of round 0 pass:
  - the test above;
  - "A favorite user material of an earlier version is stored by its root id";
  - "A favorite material stays a favorite when the nozzle changes";
  - "A favorite material of an earlier version is stored by its root id";
  - "A favorite user material stays a favorite after the presets are loaded again";
  - "AppSettingsAdvanced: a favorite material variant of an earlier version becomes its root".
- `after/preset-tests.txt`: all `[preset]` tests on the head pass (52 test cases).
- `after/ctest-summary.txt`: the full test suite on the head, 22 of 22 passed.
