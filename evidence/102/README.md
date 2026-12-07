# #102 (engine): import of 2.x user presets that inherit a system preset (E08 slice S3a)

Head: `e1aecd1aea65154150000cf6a79445e40e62768b` (PR #604, after review round 5), branched from master `b7a9c25f56`; the merge with master `afbbc9faa5` was built and tested too.

Before: PrusaSlicer 3.0 has no import of 2.x presets: no function reads a 2.x data directory or config
bundle (the new API does not exist on master, so the tests of the PR do not compile there).

After:
- `import-report.txt`: the report of the import of the fixture data directory
  `src/slic3r-shared/test/data/legacy_2_9_7_datadir/` (2.9.7 INI format) into the 3.0 presets of the head:
  three presets imported, an Ender print (no 3.0 counterpart), a print without a parent and a printer
  skipped with the reason.
- `written-presets.yaml.txt`: the user preset files written. Each is what 3.0 saves when its parent is
  selected on a printer where it applies and the 2.x values are set: it inherits the parent, has the
  parent's conditions (as the save path writes them) and stores only the values that differ from the
  parent (`layer_height = 0.2` of "My Speed" equals the parent's and is not stored).
- `corpus.txt`: every 2.9.7 system print, filament, SLA print and SLA material preset of the public
  2.9.7 release as the parent of a user preset: print 141 of 519, filament 9 of 5761, SLA print 6 of 6,
  SLA material 0 of 478 resolve to a preset that 3.0 offers under that name; the others are reported
  as skipped. 3.0 renamed the presets of the older printers ("0.15mm QUALITY @MK3" is
  "0.15mm QUALITY @MK3 0.4") and most filaments ("Prusament PLA @PG" is gone; the evaluated names carry
  the printer and nozzle). Resolving those through the 2.x compatibility and the printers of the
  import is slice S3b. Round 1 counted 210 filaments: 201 of them only matched a node name that the
  evaluator never offers under that name, so those imports would not have been offered anywhere.
- `inputs/`: `make_corpus.py` (writes the corpus bundle from the 2.9.7 profiles) and `CorpusTest.inc`
  (two hidden Catch2 cases appended to `LegacyPresetImporterTests.cpp` for these runs, not part of the PR).

Tests on the head: `[legacy_preset_import]` 28 cases (463 assertions), `[config]`, `[legacy_import]`,
`[preset]` and the CLI `[legacy_config]` cases pass. The whole `ctest` of the merge of the head with master
`afbbc9faa5` (20 test executables) passes.
